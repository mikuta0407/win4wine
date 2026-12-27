/* IXMLDOMDocument::load from a DOMDocument passed as VT_DISPATCH (Wine patch msxml3-load-dispatch).
 *
 * MSDN lists "a DOMDocument object" among load's sources. XP's Add Network
 * Place Wizard (netplwiz.dll) passes its transfer manifest that way, as
 * VT_DISPATCH; Wine's msxml3 took only VT_UNKNOWN and failed, so the
 * wizard's name page stayed empty and it did not finish.
 *
 * The probe parses a small document into one MSXML 3 DOMDocument and loads
 * a second one from it, as VT_DISPATCH and as VT_UNKNOWN: both must succeed
 * and give the same XML. Runs on XP too. Exit code 0 when both pass.
 *
 *   msxml-load-dispatch-test.exe
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <msxml2.h>
#include <stdio.h>

static const GUID clsid_domdoc30 =
    { 0xf5078f32, 0xc551, 0x11d3, { 0x89, 0xb9, 0x00, 0x00, 0xf8, 0x1f, 0xe2, 0x21 } };
static const GUID iid_domdoc =
    { 0x2933bf81, 0x7b36, 0x11d2, { 0xb2, 0x0e, 0x00, 0xc0, 0x4f, 0x98, 0x3e, 0x60 } };

static IXMLDOMDocument *new_doc(void)
{
    IXMLDOMDocument *doc = NULL;
    CoCreateInstance(&clsid_domdoc30, NULL, CLSCTX_INPROC_SERVER, &iid_domdoc, (void **)&doc);
    return doc;
}

static int check(IXMLDOMDocument *source, VARTYPE vt, const char *name)
{
    IXMLDOMDocument *doc = new_doc();
    VARIANT_BOOL ok = VARIANT_FALSE;
    BSTR xml = NULL;
    VARIANT v;
    HRESULT hr;
    int failed;

    VariantInit(&v);
    V_VT(&v) = vt;
    V_DISPATCH(&v) = (IDispatch *)source;
    hr = IXMLDOMDocument_load(doc, v, &ok);
    if (hr == S_OK)
        IXMLDOMDocument_get_xml(doc, &xml);
    failed = hr != S_OK || ok != VARIANT_TRUE || !xml || !wcsstr(xml, L"<place name=\"Public\"/>");
    printf("%s load from %s: hr %#lx, success %d, xml %ls\n", failed ? "FAIL" : "PASS", name,
           (unsigned long)hr, ok == VARIANT_TRUE, xml ? xml : L"(none)");
    SysFreeString(xml);
    IXMLDOMDocument_Release(doc);
    return failed;
}

int wmain(void)
{
    IXMLDOMDocument *source;
    VARIANT_BOOL ok = VARIANT_FALSE;
    BSTR text;
    int failed = 0;

    CoInitialize(NULL);
    source = new_doc();
    if (!source)
    {
        printf("FAIL no MSXML 3 DOMDocument\n");
        return 1;
    }
    text = SysAllocString(L"<manifest><place name=\"Public\"/></manifest>");
    IXMLDOMDocument_loadXML(source, text, &ok);
    SysFreeString(text);
    if (ok != VARIANT_TRUE)
    {
        printf("FAIL loadXML\n");
        return 1;
    }
    failed += check(source, VT_DISPATCH, "VT_DISPATCH");
    failed += check(source, VT_UNKNOWN, "VT_UNKNOWN");
    IXMLDOMDocument_Release(source);
    CoUninitialize();
    return failed;
}
