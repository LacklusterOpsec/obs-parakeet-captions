/*
 * manager-dialog.cpp - the Qt model manager: a Models table with live progress
 * and a Speakers tab for rename/merge. Opened from the native properties pane;
 * everything it reads and writes goes through the existing C APIs.
 */

#include "manager-dialog.h"

#include <algorithm>

#include <QAbstractItemView>
#include <QCloseEvent>
#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QProgressBar>
#include <QPushButton>
#include <QShowEvent>
#include <QString>
#include <QTabWidget>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVariant>
#include <QVBoxLayout>

#include <obs-frontend-api.h>

extern "C" {
#include <obs-module.h>

#include "caption-worker.h"
#include "model-catalog.h"
#include "model-download.h"
#include "model-manager.h"
#include "model-store.h"
#include "status-text.h"
}

namespace {

enum ModelColumn { ColName = 0, ColFamily, ColSize, ColScore, ColLicence, ColState, ColCount };
enum { MaxCatalogueRows = 256 };

/* Table item with an optional numeric sort key; text columns compare
 * case-insensitively. */
class ModelTableItem : public QTableWidgetItem {
public:
	explicit ModelTableItem(const QString &text) : QTableWidgetItem(text) {}
	ModelTableItem(const QString &text, double sort_key)
		: QTableWidgetItem(text), sort_key_(sort_key), numeric_(true)
	{
	}
	void setSortKey(double key)
	{
		sort_key_ = key;
		numeric_ = true;
	}
	bool operator<(const QTableWidgetItem &other) const override
	{
		const auto *rhs = dynamic_cast<const ModelTableItem *>(&other);
		if (numeric_ && rhs && rhs->numeric_) {
			if (sort_key_ != rhs->sort_key_)
				return sort_key_ < rhs->sort_key_;
			return QString::compare(text(), other.text(), Qt::CaseInsensitive) < 0;
		}
		return QString::compare(text(), other.text(), Qt::CaseInsensitive) < 0;
	}

private:
	double sort_key_ = 0.0;
	bool numeric_ = false;
};

QString ui_text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString family_of(const QString &filename)
{
	QString base = filename;
	if (base.endsWith(".gguf", Qt::CaseInsensitive))
		base.chop(5);

	int dash = base.lastIndexOf('-');
	if (dash > 0) {
		const QString tail = base.mid(dash + 1).toLower();
		bool quant = false;
		if (!tail.isEmpty() && tail[0] == 'q' && tail.size() > 1 && tail[1].isDigit())
			quant = true;
		else if (tail == "f16" || tail == "f32" || tail == "packed")
			quant = true;
		if (quant)
			base.truncate(dash);
	}
	return base;
}

QString size_text(unsigned long long bytes)
{
	if (bytes >= 1024ull * 1024ull * 1024ull)
		return QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2) + " GB";
	return QString::number(bytes / (1024.0 * 1024.0), 'f', 0) + " MB";
}

ModelTableItem *make_score_item(const char *filename)
{
	pc_model_rating rating;
	if (!pc_model_rate(filename, &rating)) {
		auto *item = new ModelTableItem(ui_text("ModelScoreUnavailable"), -1.0);
		item->setToolTip(ui_text("ModelScoreNoEstimate"));
		return item;
	}
	auto *item = new ModelTableItem(QString::number(rating.score, 'f', 1), rating.score);
	QString tip = ui_text("ModelScoreTooltip");
	tip = tip.arg(QString::number(rating.speed, 'f', 1));
	tip = tip.arg(QString::number(rating.quality, 'f', 1));
	tip = tip.arg(QString::number(rating.score, 'f', 1));
	item->setToolTip(tip);
	return item;
}

QString state_text(const QString &name, const QString &downloading_for, int progress_pct,
		   const QString &current_model)
{
	if (!downloading_for.isEmpty() && downloading_for == name)
		return ui_text("ModelStateDownloading").arg(progress_pct);

	pc_local_state state = pc_model_local_brief(name.toUtf8().constData());
	QString text;
	switch (state) {
	case PC_LOCAL_PRESENT:
		text = ui_text("ModelPresent");
		break;
	case PC_LOCAL_PARTIAL:
		text = ui_text("ModelPartial");
		break;
	case PC_LOCAL_MISMATCH:
		text = ui_text("ModelMismatch");
		break;
	default:
		text = ui_text("ModelMissing");
		break;
	}
	if (!current_model.isEmpty() && current_model == name)
		text += ui_text("ModelStateInUseSuffix");
	return text;
}

double state_rank(const QString &name, const QString &downloading_for, const QString &current_model)
{
	if (!downloading_for.isEmpty() && downloading_for == name)
		return 3.0; /* downloading */
	pc_local_state state = pc_model_local_brief(name.toUtf8().constData());
	double rank = 1.0; /* not downloaded */
	switch (state) {
	case PC_LOCAL_PRESENT:
		rank = 4.0;
		break;
	case PC_LOCAL_PARTIAL:
		rank = 2.0;
		break;
	case PC_LOCAL_MISMATCH:
		rank = 0.0;
		break;
	default:
		break;
	}
	if (!current_model.isEmpty() && current_model == name)
		rank = 5.0; /* downloaded and in use */
	return rank;
}

QString basename_of(const char *path)
{
	if (!path || !*path)
		return QString();
	QString s = QString::fromUtf8(path);
	s.replace('\\', '/');
	return s.mid(s.lastIndexOf('/') + 1);
}

} // namespace

class ManagerDialog : public QDialog {
public:
	explicit ManagerDialog(const pc_manager_hooks &hooks, QWidget *parent);
	~ManagerDialog() override;
	void *owner() const { return hooks.user; }
	void filter_gone();

protected:
	void closeEvent(QCloseEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void build_models_tab(QWidget *page);
	void build_speakers_tab(QWidget *page);
	void populate_models();
	void update_catalogue_note();
	void apply_filter(const QString &text);
	void sort_models();
	void on_header_clicked(int column);
	void restore_model_selection(const QString &name);
	void tick();
	void update_models_state();
	void update_applied();
	void update_buttons();
	void update_progress();
	void refresh_speakers();
	void update_merge_button();
	QString selected_model() const;
	bool selected_is_catalogue(QString *sha, unsigned long long *size) const;
	QString current_model_path() const;
	QString current_model_name() const;
	pc_worker *worker() const;

	void on_refresh();
	void on_selection_changed();
	void on_download();
	void on_cancel();
	void on_use();
	void on_speaker_changed(QTableWidgetItem *item);
	void on_merge();

	pc_manager_hooks hooks;
	int catalogue_count_seen = -1;
	bool updating_speakers = false;
	QString start_error;
	QString shown_applied;

	QTabWidget *tabs = nullptr;

	QLineEdit *filter_edit = nullptr;
	QPushButton *btn_refresh = nullptr;
	QLabel *catalogue_note = nullptr;
	QTableWidget *models = nullptr;
	int sort_column = ColScore;
	Qt::SortOrder sort_order = Qt::DescendingOrder;
	QPushButton *btn_download = nullptr;
	QPushButton *btn_cancel = nullptr;
	QPushButton *btn_use = nullptr;
	QLabel *progress_label = nullptr;
	QLabel *applied_label = nullptr;
	QProgressBar *progress_bar = nullptr;

	QTableWidget *speakers = nullptr;
	QPushButton *btn_merge = nullptr;
	QLabel *speakers_note = nullptr;
	QTimer *timer = nullptr;
};

static ManagerDialog *g_dialog = nullptr;

ManagerDialog::ManagerDialog(const pc_manager_hooks &h, QWidget *parent)
	: QDialog(parent), hooks(h)
{
	setWindowTitle(ui_text("ModelManagerTitle"));
	setMinimumSize(820, 520);
	resize(1080, 640);
	setAttribute(Qt::WA_DeleteOnClose);

	tabs = new QTabWidget(this);
	QWidget *models_page = new QWidget;
	QWidget *speakers_page = new QWidget;
	build_models_tab(models_page);
	build_speakers_tab(speakers_page);
	tabs->addTab(models_page, ui_text("ModelManagerTabModels"));
	tabs->addTab(speakers_page, ui_text("ModelManagerTabSpeakers"));

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(tabs);

	populate_models();
	update_catalogue_note();
	update_buttons();
	update_progress();
	update_applied();
	refresh_speakers();

	/* Started in showEvent and stopped while hidden. */
	timer = new QTimer(this);
	timer->setInterval(250);
	connect(timer, &QTimer::timeout, this, [this]() { tick(); });
}

ManagerDialog::~ManagerDialog()
{
	if (g_dialog == this)
		g_dialog = nullptr;
}

void ManagerDialog::filter_gone()
{
	hooks.user = nullptr;
	if (timer)
		timer->stop();
	hide();
	close();
	deleteLater();
}

void ManagerDialog::closeEvent(QCloseEvent *event)
{
	if (timer)
		timer->stop();
	QDialog::closeEvent(event);
}

void ManagerDialog::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	if (timer) {
		timer->start();
		tick();
	}
}

void ManagerDialog::hideEvent(QHideEvent *event)
{
	if (timer)
		timer->stop();
	QDialog::hideEvent(event);
}

pc_worker *ManagerDialog::worker() const
{
	if (!hooks.user || !hooks.get_worker)
		return nullptr;
	return static_cast<pc_worker *>(hooks.get_worker(hooks.user));
}

QString ManagerDialog::current_model_path() const
{
	if (!hooks.user || !hooks.get_model_path)
		return QString();
	const char *path = hooks.get_model_path(hooks.user);
	return path ? QString::fromUtf8(path) : QString();
}

QString ManagerDialog::current_model_name() const
{
	return basename_of(current_model_path().toUtf8().constData());
}

void ManagerDialog::build_models_tab(QWidget *page)
{
	auto *layout = new QVBoxLayout(page);

	auto *filter_row = new QHBoxLayout;
	filter_edit = new QLineEdit;
	filter_edit->setPlaceholderText(ui_text("ModelFilterPlaceholder"));
	filter_edit->setClearButtonEnabled(true);
	btn_refresh = new QPushButton(ui_text("ModelRefresh"));
	filter_row->addWidget(filter_edit, 1);
	filter_row->addWidget(btn_refresh);
	layout->addLayout(filter_row);
	connect(filter_edit, &QLineEdit::textChanged, this,
		[this](const QString &text) { apply_filter(text); });
	connect(btn_refresh, &QPushButton::clicked, this, [this]() { on_refresh(); });

	catalogue_note = new QLabel;
	catalogue_note->setWordWrap(true);
	catalogue_note->setVisible(false);
	layout->addWidget(catalogue_note);

	models = new QTableWidget(0, ColCount);
	models->setHorizontalHeaderLabels({ui_text("ModelColumnModel"), ui_text("ModelColumnFamily"),
					  ui_text("ModelColumnSize"), ui_text("ModelColumnScore"),
					  ui_text("ModelColumnLicence"), ui_text("ModelColumnState")});
	models->setSelectionBehavior(QAbstractItemView::SelectRows);
	models->setSelectionMode(QAbstractItemView::SingleSelection);
	models->setEditTriggers(QAbstractItemView::NoEditTriggers);
	models->verticalHeader()->setVisible(false);
	models->horizontalHeader()->setStretchLastSection(true);
	models->horizontalHeader()->setSectionsClickable(true);
	models->horizontalHeader()->setSortIndicatorShown(true);
	models->horizontalHeader()->setSortIndicator(sort_column, sort_order);
	if (QTableWidgetItem *score_header = models->horizontalHeaderItem(ColScore))
		score_header->setToolTip(ui_text("ModelScoreHeaderTip"));
	models->setColumnWidth(ColName, 310);
	models->setColumnWidth(ColFamily, 170);
	models->setColumnWidth(ColSize, 85);
	models->setColumnWidth(ColScore, 112);
	models->setColumnWidth(ColLicence, 190);
	layout->addWidget(models, 1);
	connect(models, &QTableWidget::itemSelectionChanged, this,
		[this]() { on_selection_changed(); });
	connect(models->horizontalHeader(), &QHeaderView::sectionClicked, this,
		[this](int column) { on_header_clicked(column); });

	auto *row = new QHBoxLayout;
	btn_download = new QPushButton(ui_text("ModelDownloadAction"));
	btn_cancel = new QPushButton(ui_text("ModelCancelAction"));
	btn_use = new QPushButton(ui_text("ModelUseButton"));
	row->addWidget(btn_download);
	row->addWidget(btn_cancel);
	row->addWidget(btn_use);
	row->addStretch(1);
	layout->addLayout(row);
	connect(btn_download, &QPushButton::clicked, this, [this]() { on_download(); });
	connect(btn_cancel, &QPushButton::clicked, this, [this]() { on_cancel(); });
	connect(btn_use, &QPushButton::clicked, this, [this]() { on_use(); });

	progress_label = new QLabel;
	layout->addWidget(progress_label);

	progress_bar = new QProgressBar;
	progress_bar->setRange(0, 1000);
	progress_bar->setValue(0);
	progress_bar->setTextVisible(false);
	progress_bar->setVisible(false);
	layout->addWidget(progress_bar);

	applied_label = new QLabel;
	applied_label->setWordWrap(true);
	applied_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addWidget(applied_label);
}

void ManagerDialog::build_speakers_tab(QWidget *page)
{
	auto *layout = new QVBoxLayout(page);

	speakers_note = new QLabel;
	speakers_note->setWordWrap(true);
	layout->addWidget(speakers_note);

	speakers = new QTableWidget(0, 3);
	speakers->setHorizontalHeaderLabels({ui_text("SpeakerColumnName"), ui_text("SpeakerColumnSamples"),
					     ui_text("SpeakerColumnScore")});
	speakers->setSelectionBehavior(QAbstractItemView::SelectRows);
	speakers->setSelectionMode(QAbstractItemView::ExtendedSelection);
	speakers->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
	speakers->verticalHeader()->setVisible(false);
	speakers->horizontalHeader()->setStretchLastSection(true);
	speakers->setColumnWidth(0, 320);
	layout->addWidget(speakers, 1);
	connect(speakers, &QTableWidget::itemChanged, this,
		[this](QTableWidgetItem *item) { on_speaker_changed(item); });
	connect(speakers->selectionModel(), &QItemSelectionModel::selectionChanged, this,
		[this]() { update_merge_button(); });

	auto *row = new QHBoxLayout;
	btn_merge = new QPushButton(ui_text("SpeakerMergeUpper"));
	row->addWidget(btn_merge);
	row->addStretch(1);
	layout->addLayout(row);
	connect(btn_merge, &QPushButton::clicked, this, [this]() { on_merge(); });
}

void ManagerDialog::populate_models()
{
	pc_model_entry entries[MaxCatalogueRows];
	pc_local_file locals[128];
	const QString keep = selected_model();
	const int count = pc_models_snapshot(entries, MaxCatalogueRows);
	const int local_count = pc_model_local_files(locals, 128);

	models->blockSignals(true);
	models->setRowCount(0);

	for (int i = 0; i < count; ++i) {
		const pc_model_entry &entry = entries[i];
		const QString path = QString::fromUtf8(entry.path);
		int row = models->rowCount();
		models->insertRow(row);
		auto *name = new ModelTableItem(path);
		name->setData(Qt::UserRole, path);
		name->setData(Qt::UserRole + 1, QString::fromUtf8(entry.sha256));
		name->setData(Qt::UserRole + 2, QVariant::fromValue<qulonglong>(entry.size));
		name->setData(Qt::UserRole + 3, true);
		models->setItem(row, ColName, name);
		models->setItem(row, ColFamily, new ModelTableItem(family_of(path)));
		models->setItem(row, ColSize,
				new ModelTableItem(size_text(entry.size), (double)entry.size));
		models->setItem(row, ColScore, make_score_item(entry.path));
		models->setItem(row, ColLicence,
				new ModelTableItem(QString::fromUtf8(pc_model_licence(entry.path))));
	}

	/* Local files that are not in the catalogue stay visible. */
	for (int i = 0; i < local_count; ++i) {
		const QString name = QString::fromUtf8(locals[i].name);
		bool known = false;
		for (int r = 0; r < models->rowCount(); ++r) {
			if (models->item(r, ColName)->data(Qt::UserRole).toString() == name) {
				known = true;
				break;
			}
		}
		if (known)
			continue;
		int row = models->rowCount();
		models->insertRow(row);
		auto *item = new ModelTableItem(name);
		item->setData(Qt::UserRole, name);
		item->setData(Qt::UserRole + 1, QString());
		item->setData(Qt::UserRole + 2, QVariant::fromValue<qulonglong>(locals[i].size));
		item->setData(Qt::UserRole + 3, false);
		models->setItem(row, ColName, item);
		models->setItem(row, ColFamily, new ModelTableItem(family_of(name)));
		models->setItem(row, ColSize,
				new ModelTableItem(size_text(locals[i].size), (double)locals[i].size));
		models->setItem(row, ColScore, make_score_item(locals[i].name));
		models->setItem(row, ColLicence,
				new ModelTableItem(QString::fromUtf8(pc_model_licence(locals[i].name))));
	}

	catalogue_count_seen = count;
	update_models_state();
	if (sort_column >= 0 && sort_column < ColCount)
		models->sortItems(sort_column, sort_order);
	apply_filter(filter_edit->text());
	models->blockSignals(false);
	update_buttons();
	restore_model_selection(keep);
}

void ManagerDialog::restore_model_selection(const QString &name)
{
	if (name.isEmpty() || !models)
		return;
	for (int r = 0; r < models->rowCount(); ++r) {
		QTableWidgetItem *item = models->item(r, ColName);
		if (item && item->data(Qt::UserRole).toString() == name) {
			models->selectRow(r);
			return;
		}
	}
}

void ManagerDialog::sort_models()
{
	if (!models)
		return;
	const QString keep = selected_model();
	models->blockSignals(true);
	if (sort_column >= 0 && sort_column < ColCount)
		models->sortItems(sort_column, sort_order);
	apply_filter(filter_edit->text());
	models->blockSignals(false);
	restore_model_selection(keep);
	update_buttons();
}

void ManagerDialog::on_header_clicked(int column)
{
	if (!models || column < 0 || column >= ColCount)
		return;
	if (sort_column == column) {
		sort_order = sort_order == Qt::AscendingOrder ? Qt::DescendingOrder
							      : Qt::AscendingOrder;
	} else {
		sort_column = column;
		sort_order = (column == ColScore || column == ColSize) ? Qt::DescendingOrder
								       : Qt::AscendingOrder;
	}
	models->horizontalHeader()->setSortIndicator(sort_column, sort_order);
	sort_models();
}

void ManagerDialog::update_catalogue_note()
{
	const int count = pc_models_count();
	const bool loading = pc_models_is_loading() != 0;
	char err_buf[256] = {0};
	pc_models_error_copy(err_buf, sizeof(err_buf));
	const QString err = QString::fromUtf8(err_buf).trimmed();
	QString note;
	bool visible = true;

	if (count == 0) {
		if (loading)
			note = ui_text("CatalogueLoading");
		else if (!err.isEmpty())
			note = ui_text("ModelListUnavailable")
				       .arg(err);
		else
			note = ui_text("ModelListEmpty");
	} else if (loading) {
		note = ui_text("ModelListRefreshing");
	} else if (!err.isEmpty()) {
		note = ui_text("ModelListStale").arg(err);
	} else {
		visible = false;
	}
	catalogue_note->setText(note);
	catalogue_note->setVisible(visible);
}

QString ManagerDialog::selected_model() const
{
	if (!models || !models->selectionModel())
		return QString();
	const auto rows = models->selectionModel()->selectedRows(ColName);
	if (rows.isEmpty())
		return QString();
	QTableWidgetItem *item = models->item(rows.first().row(), ColName);
	return item ? item->data(Qt::UserRole).toString() : QString();
}

bool ManagerDialog::selected_is_catalogue(QString *sha, unsigned long long *size) const
{
	if (!models || !models->selectionModel())
		return false;
	const auto rows = models->selectionModel()->selectedRows(ColName);
	if (rows.isEmpty())
		return false;
	QTableWidgetItem *item = models->item(rows.first().row(), ColName);
	if (!item || !item->data(Qt::UserRole + 3).toBool())
		return false;
	if (sha)
		*sha = item->data(Qt::UserRole + 1).toString();
	if (size)
		*size = item->data(Qt::UserRole + 2).toULongLong();
	return true;
}

void ManagerDialog::apply_filter(const QString &text)
{
	const QString needle = text.trimmed();
	for (int r = 0; r < models->rowCount(); ++r) {
		if (needle.isEmpty()) {
			models->setRowHidden(r, false);
			continue;
		}
		QString hay;
		for (int c = 0; c < ColCount; ++c) {
			if (c == ColState || c == ColScore)
				continue;
			QTableWidgetItem *it = models->item(r, c);
			if (it)
				hay += it->text() + " ";
		}
		models->setRowHidden(r, !hay.contains(needle, Qt::CaseInsensitive));
	}
}

void ManagerDialog::update_models_state()
{
	const pc_download *dl = pc_models_active();
	const pc_dl_state state = dl ? pc_download_state(dl) : PC_DL_DONE;
	const bool running = dl && state == PC_DL_RUNNING;
	const QString downloading_for =
		running ? QString::fromUtf8(pc_download_filename(dl)) : QString();
	int pct = 0;
	if (running) {
		unsigned long long total = pc_download_total(dl);
		if (total > 0)
			pct = (int)(100.0 * (double)pc_download_bytes(dl) / (double)total);
	}
	const QString current = current_model_name();

	for (int r = 0; r < models->rowCount(); ++r) {
		QTableWidgetItem *name_item = models->item(r, ColName);
		if (!name_item)
			continue;
		const QString name = name_item->data(Qt::UserRole).toString();
		const QString text = state_text(name, downloading_for, pct, current);
		const double rank = state_rank(name, downloading_for, current);
		auto *it = dynamic_cast<ModelTableItem *>(models->item(r, ColState));
		if (!it) {
			models->setItem(r, ColState, new ModelTableItem(text, rank));
		} else {
			it->setSortKey(rank);
			if (it->text() != text)
				it->setText(text);
		}
	}
}

void ManagerDialog::update_applied()
{
	const QString path = current_model_path();
	if (path == shown_applied)
		return;
	shown_applied = path;
	applied_label->setText(path.isEmpty() ? ui_text("ModelUsingNone")
					      : ui_text("ModelUsing").arg(path));
}

void ManagerDialog::update_progress()
{
	char buf[620];
	const pc_download *dl = pc_models_active();
	pc_severity sev;

	if (!start_error.isEmpty() && (!dl || pc_download_state(dl) != PC_DL_RUNNING)) {
		progress_label->setText(ui_text("ModelDownloadNotStarted").arg(start_error));
		progress_label->setStyleSheet("color: #e05555;");
		progress_bar->setVisible(false);
		return;
	}

	if (dl) {
		char message[400];
		pc_download_message(dl, message, sizeof(message));
		sev = pc_status_download(buf, sizeof(buf), 1, pc_download_state(dl),
					 pc_download_bytes(dl), pc_download_total(dl), message);
	} else {
		sev = pc_status_download(buf, sizeof(buf), 0, PC_DL_RUNNING, 0, 0, "");
	}
	progress_label->setText(QString::fromUtf8(buf));
	progress_label->setStyleSheet(sev == PC_SEV_ERROR
					      ? "color: #e05555;"
					      : sev == PC_SEV_WARNING ? "color: #e0a030;" : "");

	const bool running = dl && pc_download_state(dl) == PC_DL_RUNNING;
	progress_bar->setVisible(running);
	if (running) {
		unsigned long long total = pc_download_total(dl);
		unsigned long long done = pc_download_bytes(dl);
		progress_bar->setValue(total ? (int)(1000.0 * (double)done / (double)total) : 0);
	}
}

void ManagerDialog::update_buttons()
{
	const QString name = selected_model();
	QString sha;
	unsigned long long size = 0;
	const bool catalogue = selected_is_catalogue(&sha, &size);
	const bool present = !name.isEmpty() &&
			     pc_model_local_brief(name.toUtf8().constData()) == PC_LOCAL_PRESENT;
	const pc_download *dl = pc_models_active();
	const bool running = dl && pc_download_state(dl) == PC_DL_RUNNING;

	btn_refresh->setEnabled(pc_models_is_loading() == 0);
	btn_download->setEnabled(catalogue && !present && !running);
	btn_cancel->setEnabled(running);
	btn_use->setEnabled(present);
	Q_UNUSED(size);
}

void ManagerDialog::on_refresh()
{
	pc_models_refresh();
	update_catalogue_note();
	update_buttons();
}

void ManagerDialog::on_selection_changed()
{
	update_buttons();
}

void ManagerDialog::on_download()
{
	const QString name = selected_model();
	QString sha;
	unsigned long long size = 0;
	if (name.isEmpty() || !selected_is_catalogue(&sha, &size))
		return;
	char err[256] = {0};
	if (pc_models_download(name.toUtf8().constData(), sha.toUtf8().constData(), size, err,
			       sizeof(err))) {
		start_error.clear();
	} else {
		start_error = err[0] ? QString::fromUtf8(err) : ui_text("ModelDownloadStartFailed");
	}
	update_progress();
	update_models_state();
	update_buttons();
}

void ManagerDialog::on_cancel()
{
	pc_models_cancel();
	/* Let the worker observe the flag before sampling the state. */
	for (int i = 0; i < 50; ++i) {
		const pc_download *dl = pc_models_active();
		if (!dl || pc_download_state(dl) != PC_DL_RUNNING)
			break;
		QThread::msleep(10);
	}
	update_progress();
	update_models_state();
	update_buttons();
}

void ManagerDialog::on_use()
{
	const QString name = selected_model();
	if (name.isEmpty() || !hooks.apply_model || !hooks.user)
		return;
	if (pc_model_local_brief(name.toUtf8().constData()) != PC_LOCAL_PRESENT)
		return;
	char path[600];
	if (pc_model_path(name.toUtf8().constData(), path, sizeof(path)) != 0)
		return;
	hooks.apply_model(hooks.user, path);
	shown_applied.clear();
	update_applied();
	update_models_state();
	update_buttons();
}

void ManagerDialog::refresh_speakers()
{
	pc_worker *w = worker();
	const int count = w ? pc_worker_speaker_count(w) : 0;

	/* Do not resize rows or overwrite text while the user is editing a name. */
	QLineEdit *editor = speakers->viewport()->findChild<QLineEdit *>();
	if (editor && editor->isVisible()) {
		update_merge_button();
		return;
	}

	updating_speakers = true;
	if (speakers->rowCount() != count)
		speakers->setRowCount(count);
	for (int i = 0; i < count; ++i) {
		char name[128] = {0};
		int samples = 0;
		float score = 0.0f;
		if (pc_worker_speaker_info(w, i, name, sizeof(name), &samples, &score) != 0)
			continue;
		const QString n = QString::fromUtf8(name);
		const QString s = QString::number(samples);
		const QString sc = QString::number(score, 'f', 2);

		if (!speakers->item(i, 0)) {
			auto *name_item = new QTableWidgetItem(n);
			name_item->setFlags(name_item->flags() | Qt::ItemIsEditable);
			speakers->setItem(i, 0, name_item);
			speakers->setItem(i, 1, new QTableWidgetItem(s));
			speakers->setItem(i, 2, new QTableWidgetItem(sc));
		} else {
			QTableWidgetItem *name_item = speakers->item(i, 0);
			if (name_item->text() != n)
				name_item->setText(n);
			if (!speakers->item(i, 1))
				speakers->setItem(i, 1, new QTableWidgetItem(s));
			else if (speakers->item(i, 1)->text() != s)
				speakers->item(i, 1)->setText(s);
			if (!speakers->item(i, 2))
				speakers->setItem(i, 2, new QTableWidgetItem(sc));
			else if (speakers->item(i, 2)->text() != sc)
				speakers->item(i, 2)->setText(sc);
		}
		for (int c = 1; c < 3; ++c) {
			QTableWidgetItem *it = speakers->item(i, c);
			if (it)
				it->setFlags(it->flags() & ~Qt::ItemIsEditable);
		}
	}
	updating_speakers = false;

	speakers_note->setText(count == 0 ? ui_text("SpeakerManagerEmpty")
					  : ui_text("SpeakerManagerNote"));
	update_merge_button();
}

void ManagerDialog::update_merge_button()
{
	if (!speakers || !speakers->selectionModel()) {
		if (btn_merge)
			btn_merge->setEnabled(false);
		return;
	}
	const auto rows = speakers->selectionModel()->selectedRows(0);
	btn_merge->setEnabled(worker() != nullptr && rows.size() == 2);
}

void ManagerDialog::on_speaker_changed(QTableWidgetItem *item)
{
	if (updating_speakers || !item || item->column() != 0)
		return;
	pc_worker *w = worker();
	if (!w)
		return;
	const QString name = item->text().trimmed();
	if (name.isEmpty()) {
		refresh_speakers();
		return;
	}
	pc_worker_speaker_rename(w, item->row(), name.toUtf8().constData());
	refresh_speakers();
}

void ManagerDialog::on_merge()
{
	pc_worker *w = worker();
	if (!w)
		return;
	QList<int> rows;
	const auto selected = speakers->selectionModel()->selectedRows(0);
	for (const QModelIndex &idx : selected)
		rows.append(idx.row());
	if (rows.size() != 2)
		return;
	std::sort(rows.begin(), rows.end());
	/* The upper row survives; the lower one is merged into it. */
	pc_worker_speaker_merge(w, rows.at(1), rows.at(0));
	speakers->clearSelection();
	refresh_speakers();
}

void ManagerDialog::tick()
{
	const int count = pc_models_count();
	if (count != catalogue_count_seen)
		populate_models();
	update_catalogue_note();
	update_models_state();
	update_applied();
	update_progress();
	update_buttons();
	refresh_speakers();
}

void pc_manager_dialog_open(const pc_manager_hooks *hooks)
{
	if (!hooks)
		return;
	if (g_dialog) {
		if (g_dialog->owner() == hooks->user) {
			g_dialog->raise();
			g_dialog->activateWindow();
			return;
		}
		delete g_dialog;
		g_dialog = nullptr;
	}
	QWidget *parent = static_cast<QWidget *>(obs_frontend_get_main_window());
	g_dialog = new ManagerDialog(*hooks, parent);
	g_dialog->show();
	g_dialog->raise();
	g_dialog->activateWindow();
}

void pc_manager_dialog_filter_gone(void *user)
{
	if (g_dialog && g_dialog->owner() == user)
		g_dialog->filter_gone();
}

void pc_manager_dialog_shutdown(void)
{
	if (g_dialog) {
		delete g_dialog;
		g_dialog = nullptr;
	}
}
