#include "caption-publisher.h"

#include <windows.h>

#include <obs.h>
#include <stdlib.h>
#include <string.h>

#include "caption-text.h"
#include "parakeet-common.h"

struct pc_publisher {
	CRITICAL_SECTION lock;
	char name[160];
	char latest[4096];
	int dirty;
	int in_flight;
	int stopped;
	LONG refs;
	obs_source_t *source;
};

static void publisher_addref(pc_publisher *p)
{
	InterlockedIncrement(&p->refs);
}

static void publisher_release(pc_publisher *p)
{
	if (InterlockedDecrement(&p->refs) != 0)
		return;
	if (p->source) {
		obs_source_release(p->source);
		p->source = NULL;
	}
	DeleteCriticalSection(&p->lock);
	free(p);
}

static void publisher_task(void *param)
{
	pc_publisher *p = param;

	for (;;) {
		char text[4096];
		obs_source_t *source;
		int again = 0;

		EnterCriticalSection(&p->lock);
		if (p->stopped) {
			p->in_flight = 0;
			LeaveCriticalSection(&p->lock);
			break;
		}
		snprintf(text, sizeof(text), "%s", p->latest);
		p->dirty = 0;
		/* Resolve the source on the UI thread, then keep a reference so later
		 * updates do not repeat the name lookup. */
		if (!p->source)
			p->source = obs_get_source_by_name(p->name);
		source = p->source;
		LeaveCriticalSection(&p->lock);

		if (source)
			pc_text_set(source, text);

		EnterCriticalSection(&p->lock);
		if (p->stopped) {
			p->in_flight = 0;
		} else if (p->dirty) {
			again = 1;
		} else {
			p->in_flight = 0;
		}
		LeaveCriticalSection(&p->lock);
		if (!again)
			break;
	}
	publisher_release(p);
}

pc_publisher *pc_publisher_create(const char *text_name)
{
	pc_publisher *p = calloc(1, sizeof(*p));

	if (!p)
		return NULL;
	InitializeCriticalSection(&p->lock);
	snprintf(p->name, sizeof(p->name), "%s", text_name ? text_name : "");
	p->refs = 1;
	return p;
}

void pc_publisher_destroy(pc_publisher *p)
{
	if (!p)
		return;
	EnterCriticalSection(&p->lock);
	p->stopped = 1;
	p->dirty = 0;
	LeaveCriticalSection(&p->lock);
	publisher_release(p);
}

void pc_publisher_publish(pc_publisher *p, const char *text)
{
	int queue_task = 0;

	if (!p)
		return;
	EnterCriticalSection(&p->lock);
	if (p->stopped) {
		LeaveCriticalSection(&p->lock);
		return;
	}
	snprintf(p->latest, sizeof(p->latest), "%s", text ? text : "");
	p->dirty = 1;
	if (!p->in_flight) {
		p->in_flight = 1;
		publisher_addref(p);
		queue_task = 1;
	}
	LeaveCriticalSection(&p->lock);
	if (queue_task)
		obs_queue_task(OBS_TASK_UI, publisher_task, p, false);
}
