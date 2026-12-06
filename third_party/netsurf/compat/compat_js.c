/*
 * Zenku port of NetSurf: JavaScript engine stubs.
 *
 * The port builds without a JavaScript engine; every entry point is inert so
 * the HTML handler, event dispatcher and fetch layer compile and run, just
 * without script execution.
 */

#include <javascript/js.h>
#include <javascript/fetcher.h>

void js_initialise(void)
{
}

void js_finalise(void)
{
}

nserror js_newheap(int timeout, jsheap **heap)
{
    (void)timeout;
    if (heap) {
        *heap = NULL;
    }
    return NSERROR_OK;
}

void js_destroyheap(jsheap *heap)
{
    (void)heap;
}

nserror js_newthread(jsheap *heap, void *win_priv, void *doc_priv,
                     jsthread **thread)
{
    (void)heap;
    (void)win_priv;
    (void)doc_priv;
    if (thread) {
        *thread = NULL;
    }
    return NSERROR_NOT_IMPLEMENTED;
}

nserror js_closethread(jsthread *thread)
{
    (void)thread;
    return NSERROR_OK;
}

void js_destroythread(jsthread *thread)
{
    (void)thread;
}

bool js_exec(jsthread *thread, const uint8_t *txt, size_t txtlen,
             const char *name)
{
    (void)thread;
    (void)txt;
    (void)txtlen;
    (void)name;
    return false;
}

bool js_fire_event(jsthread *thread, const char *type, struct dom_document *doc,
                   struct dom_node *target)
{
    (void)thread;
    (void)type;
    (void)doc;
    (void)target;
    return false;
}

void js_handle_new_element(jsthread *thread, struct dom_element *node)
{
    (void)thread;
    (void)node;
}

void js_event_cleanup(jsthread *thread, struct dom_event *evt)
{
    (void)thread;
    (void)evt;
}

nserror fetch_javascript_register(void)
{
    /* No "javascript:" scheme handler; report success so fetch init proceeds
     * with the schemes the port does provide. */
    return NSERROR_OK;
}
