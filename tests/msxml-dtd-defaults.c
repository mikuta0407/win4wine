/* Attributes with a default value in the DTD (Wine patch msxml3-dtd-default-attributes).
 *
 * MSXML gives an element the attributes that its document's DTD declares
 * with a default value, though the element does not have them: Windows 7's
 * WordPad reads its settings so (getQualifiedItem of "primaryLangId"). Wine's
 * msxml3 got their declarations from libxml2 and answered S_OK with no node,
 * and WordPad crashed on it.
 *
 * The probe loads a document whose DTD gives an attribute a default value,
 * and asks the element for it in three ways (getAttribute,
 * getAttributeNode, the attributes' getQualifiedItem), and for an attribute
 * the element has itself. Prints PASS or FAIL per check; exit code 0 when
 * all pass.
 *
 *   msxml-dtd-defaults-test.exe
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
static const GUID iid_element =
    { 0x2933bf86, 0x7b36, 0x11d2, { 0xb2, 0x0e, 0x00, 0xc0, 0x4f, 0x98, 0x3e, 0x60 } };

static int failures;

static void check(int ok, const char *what, const WCHAR *value)
{
    printf("%s %s: %ls\n", ok ? "PASS" : "FAIL", what, value ? value : L"(none)");
    if (!ok) failures++;
}

static void node_value(IXMLDOMNode *node, VARIANT *value)
{
    VariantInit(value);
    if (node) IXMLDOMNode_get_nodeValue(node, value);
}

int wmain(void)
{
    static const WCHAR text[] =
        L"<!DOCTYPE settings [<!ELEMENT settings (lang)>"
        L"<!ELEMENT lang EMPTY>"
        L"<!ATTLIST lang primaryLangId CDATA \"17\" subLangId CDATA \"1\" name CDATA #IMPLIED>]>"
        L"<settings><lang name=\"ja\"/></settings>";
    IXMLDOMNamedNodeMap *map = NULL;
    IXMLDOMAttribute *attribute = NULL;
    IXMLDOMDocument *doc = NULL;
    IXMLDOMElement *element = NULL;
    IXMLDOMNode *node = NULL, *item = NULL;
    VARIANT_BOOL ok = VARIANT_FALSE;
    VARIANT value;
    BSTR string;
    HRESULT hr;

    CoInitialize(NULL);
    if (FAILED(CoCreateInstance(&clsid_domdoc30, NULL, CLSCTX_INPROC_SERVER, &iid_domdoc, (void **)&doc)))
    {
        printf("FAIL no MSXML 3 DOMDocument\n");
        return 1;
    }
    string = SysAllocString(text);
    hr = IXMLDOMDocument_loadXML(doc, string, &ok);
    SysFreeString(string);
    check(hr == S_OK && ok == VARIANT_TRUE, "loadXML", NULL);
    string = SysAllocString(L"settings/lang");
    IXMLDOMDocument_selectSingleNode(doc, string, &node);
    SysFreeString(string);
    if (!node || FAILED(IXMLDOMNode_QueryInterface(node, &iid_element, (void **)&element)))
    {
        printf("FAIL no lang element\n");
        return 1;
    }

    string = SysAllocString(L"primaryLangId");
    VariantInit(&value);
    hr = IXMLDOMElement_getAttribute(element, string, &value);
    check(hr == S_OK && V_VT(&value) == VT_BSTR && !wcscmp(V_BSTR(&value), L"17"), "getAttribute (default)",
          V_VT(&value) == VT_BSTR ? V_BSTR(&value) : NULL);
    VariantClear(&value);

    hr = IXMLDOMElement_getAttributeNode(element, string, &attribute);
    node_value((IXMLDOMNode *)attribute, &value);
    check(hr == S_OK && attribute && V_VT(&value) == VT_BSTR && !wcscmp(V_BSTR(&value), L"17"),
          "getAttributeNode (default)", V_VT(&value) == VT_BSTR ? V_BSTR(&value) : NULL);
    VariantClear(&value);
    if (attribute) IXMLDOMAttribute_Release(attribute);

    IXMLDOMElement_get_attributes(element, &map);
    hr = map ? IXMLDOMNamedNodeMap_getQualifiedItem(map, string, NULL, &item) : E_FAIL;
    node_value(item, &value);
    check(hr == S_OK && item && V_VT(&value) == VT_BSTR && !wcscmp(V_BSTR(&value), L"17"),
          "getQualifiedItem (default)", V_VT(&value) == VT_BSTR ? V_BSTR(&value) : NULL);
    VariantClear(&value);
    if (item) IXMLDOMNode_Release(item);
    SysFreeString(string);

    string = SysAllocString(L"name");
    item = NULL;
    hr = map ? IXMLDOMNamedNodeMap_getQualifiedItem(map, string, NULL, &item) : E_FAIL;
    node_value(item, &value);
    check(hr == S_OK && item && V_VT(&value) == VT_BSTR && !wcscmp(V_BSTR(&value), L"ja"),
          "getQualifiedItem (own)", V_VT(&value) == VT_BSTR ? V_BSTR(&value) : NULL);
    VariantClear(&value);
    if (item) IXMLDOMNode_Release(item);
    SysFreeString(string);

    if (map) IXMLDOMNamedNodeMap_Release(map);
    IXMLDOMElement_Release(element);
    IXMLDOMNode_Release(node);
    IXMLDOMDocument_Release(doc);
    CoUninitialize();
    return failures != 0;
}
