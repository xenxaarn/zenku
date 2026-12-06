/*
 * Zenku port of NetSurf: JavaScript is disabled.
 *
 * NetSurf's HTML handler calls into the JavaScript engine unconditionally, so
 * this header declares the tiny surface it needs; the implementations are
 * no-ops that report "no script ran".
 */
#ifndef NETSURF_JAVASCRIPT_JS_H
#define NETSURF_JAVASCRIPT_JS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dom/dom.h>
#include "utils/errors.h"

typedef struct jsthread jsthread;
typedef struct jsheap jsheap;

void js_initialise(void);
void js_finalise(void);
nserror js_newheap(int timeout, jsheap **heap);
void js_destroyheap(jsheap *heap);
nserror js_newthread(jsheap *heap, void *win_priv, void *doc_priv, jsthread **thread);
nserror js_closethread(jsthread *thread);
void js_destroythread(jsthread *thread);
bool js_exec(jsthread *thread, const uint8_t *txt, size_t txtlen, const char *name);
bool js_fire_event(jsthread *thread, const char *type, struct dom_document *doc, struct dom_node *target);
void js_handle_new_element(jsthread *thread, struct dom_element *node);
void js_event_cleanup(jsthread *thread, struct dom_event *evt);

#endif
