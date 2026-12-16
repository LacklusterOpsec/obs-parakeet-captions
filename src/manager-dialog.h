#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Hooks the dialog uses to reach the filter it belongs to. */
typedef struct pc_manager_hooks {
	void *user;
	/* Sets the filter's model path and applies it. */
	void (*apply_model)(void *user, const char *full_path);
	/* Current worker, or NULL; the worker may be replaced across calls. */
	void *(*get_worker)(void *user);
	/* Current model path as the filter sees it (borrowed, never NULL). */
	const char *(*get_model_path)(void *user);
} pc_manager_hooks;

/* Opens (or raises) the model manager window on the UI thread. A single
 * instance exists; opening for a different filter replaces the old one. */
void pc_manager_dialog_open(const pc_manager_hooks *hooks);

/* Closes the window if it belongs to `user`; called when the filter dies. */
void pc_manager_dialog_filter_gone(void *user);

/* Destroys the window at module unload. */
void pc_manager_dialog_shutdown(void);

#ifdef __cplusplus
}
#endif
