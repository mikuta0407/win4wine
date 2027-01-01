/* What DoDragDrop does when the drop target answers with an effect that the source
 * did not offer. XP's shell offers only DROPEFFECT_LINK for the Recycle Bin,
 * and its desktop answers DROPEFFECT_MOVE | DROPEFFECT_SCROLL.
 *
 *   drop-effects.exe [OUT]
 *
 * Each line is one drag inside the program's own window: the effects offered, the
 * target's answer, what each side was told, and whether Drop was called. It moves the
 * pointer by itself: leave the mouse alone for the few seconds it takes.
 * It uses public APIs only, so it also runs on a real XP. */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <stdio.h>

#pragma GCC diagnostic ignored "-Wunused-parameter"

static FILE *out;
static HWND window;
static DWORD answer, enter_in, over_in, drop_in, feedback;
static int queries, overs, drops, leaves;
static volatile LONG dragging;

/* Drop source: lets go once the target has seen some DragOver calls. */
static HRESULT WINAPI source_QueryInterface(IDropSource *iface, REFIID iid, void **obj)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IDropSource)) { *obj = iface; return S_OK; }
    *obj = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI source_AddRef(IDropSource *iface) { return 2; }
static ULONG WINAPI source_Release(IDropSource *iface) { return 1; }
static HRESULT WINAPI source_QueryContinueDrag(IDropSource *iface, BOOL escape, DWORD keys)
{
    if (++queries > 500) return DRAGDROP_S_CANCEL;
    return overs >= 5 ? DRAGDROP_S_DROP : S_OK;
}
static HRESULT WINAPI source_GiveFeedback(IDropSource *iface, DWORD effect)
{
    feedback = effect;
    return DRAGDROP_S_USEDEFAULTCURSORS;
}
static IDropSourceVtbl source_vtbl = { source_QueryInterface, source_AddRef, source_Release,
    source_QueryContinueDrag, source_GiveFeedback };
static IDropSource source = { &source_vtbl };

/* Drop target: always gives the same answer. */
static HRESULT WINAPI target_QueryInterface(IDropTarget *iface, REFIID iid, void **obj)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IDropTarget)) { *obj = iface; return S_OK; }
    *obj = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI target_AddRef(IDropTarget *iface) { return 2; }
static ULONG WINAPI target_Release(IDropTarget *iface) { return 1; }
static HRESULT WINAPI target_DragEnter(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL pt, DWORD *effect)
{
    enter_in = *effect;
    *effect = answer;
    return S_OK;
}
static HRESULT WINAPI target_DragOver(IDropTarget *iface, DWORD keys, POINTL pt, DWORD *effect)
{
    over_in = *effect;
    overs++;
    *effect = answer;
    return S_OK;
}
static HRESULT WINAPI target_DragLeave(IDropTarget *iface) { leaves++; return S_OK; }
static HRESULT WINAPI target_Drop(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL pt, DWORD *effect)
{
    drop_in = *effect;
    drops++;
    *effect = answer;
    return S_OK;
}
static IDropTargetVtbl target_vtbl = { target_QueryInterface, target_AddRef, target_Release,
    target_DragEnter, target_DragOver, target_DragLeave, target_Drop };
static IDropTarget target = { &target_vtbl };

/* A drag only goes on while the pointer moves. */
static DWORD WINAPI mover(void *arg)
{
    RECT rect;
    int i = 0;
    for (;;)
    {
        if (dragging)
        {
            GetWindowRect(window, &rect);
            SetCursorPos((rect.left + rect.right) / 2 + (i++ % 20), (rect.top + rect.bottom) / 2);
        }
        Sleep(20);
    }
    return 0;
}

static void drag(IDataObject *data, DWORD offered, DWORD reply)
{
    DWORD effect = 0xdeadbeef;
    HRESULT hr;

    answer = reply;
    enter_in = over_in = drop_in = feedback = 0xffffffff;
    queries = overs = drops = leaves = 0;
    InterlockedExchange(&dragging, 1);
    hr = DoDragDrop(data, &source, offered, &effect);
    InterlockedExchange(&dragging, 0);
    fprintf(out, "offered %lx answer %08lx: enter-in %lx over-in %lx feedback %08lx drops %d drop-in %lx leaves %d"
            " -> hr %08lx effect %08lx (overs %d)\n", offered, reply, enter_in, over_in, feedback, drops, drop_in,
            leaves, hr, effect, overs);
    fflush(out);
}

int main(int argc, char **argv)
{
    static const struct { DWORD offered, answer; } tests[] =
    {
        { DROPEFFECT_MOVE | DROPEFFECT_LINK, DROPEFFECT_MOVE },     /* My Computer moved on the desktop */
        { DROPEFFECT_LINK, DROPEFFECT_LINK },
        { DROPEFFECT_LINK, DROPEFFECT_MOVE },                       /* the Recycle Bin */
        { DROPEFFECT_LINK, DROPEFFECT_COPY },
        { DROPEFFECT_LINK, DROPEFFECT_MOVE | DROPEFFECT_LINK },
        { DROPEFFECT_LINK, DROPEFFECT_MOVE | DROPEFFECT_SCROLL },
        { DROPEFFECT_COPY, DROPEFFECT_MOVE },
        { DROPEFFECT_LINK, DROPEFFECT_NONE },
    };
    OSVERSIONINFOA version = { .dwOSVersionInfoSize = sizeof(version) };
    IDataObject *data = NULL;
    unsigned int i;

    out = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!out) return 2;
    GetVersionExA(&version);
    fprintf(out, "Windows %lu.%lu.%lu\n", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
    OleInitialize(NULL);
    window = CreateWindowExA(WS_EX_TOPMOST, "Static", "drop-effects", WS_POPUP | WS_VISIBLE | WS_BORDER | SS_NOTIFY,
                             200, 200, 200, 100, NULL, NULL, NULL, NULL);
    RegisterDragDrop(window, &target);
    OleGetClipboard(&data);     /* any data object will do */
    CreateThread(NULL, 0, mover, NULL, 0, NULL);
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) drag(data, tests[i].offered, tests[i].answer);
    if (data) IDataObject_Release(data);
    RevokeDragDrop(window);
    DestroyWindow(window);
    OleUninitialize();
    return 0;
}
