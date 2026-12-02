/* Do XP's database components work? Creates an .mdb with ADOX over the Jet 4.0 OLE DB
 * provider, writes rows through ADO and reads them back with a Recordset, as database
 * programs of XP's time do (plans/jet.md). Late bound (IDispatch), so no headers of
 * MDAC are needed. 32-bit only, as XP's Jet is.
 *
 *   jet-test.exe [FILE.mdb]      create FILE (default jet-probe.mdb, removed first)
 *   jet-test.exe --read FILE     count the rows of every table of an existing database
 *
 * Prints each step; exit code 0 when all passed.
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <stdarg.h>
#include <stdio.h>

static int failed;

static HRESULT invoke(IDispatch *obj, const WCHAR *name, WORD flags, VARIANT *result, int count, ...)
{
    DISPID id, put = DISPID_PROPERTYPUT;
    VARIANT args[8];
    DISPPARAMS params = { args, NULL, count, 0 };
    EXCEPINFO info = { 0 };
    LPOLESTR names = (LPOLESTR)name;
    va_list list;
    HRESULT hr;
    int i;

    hr = IDispatch_GetIDsOfNames(obj, &IID_NULL, &names, 1, LOCALE_USER_DEFAULT, &id);
    if (FAILED(hr)) return hr;
    va_start(list, count);
    for (i = count - 1; i >= 0; i--) args[i] = *va_arg(list, VARIANT *);
    va_end(list);
    if (flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF))
    {
        params.rgdispidNamedArgs = &put;
        params.cNamedArgs = 1;
    }
    if (result) VariantInit(result);
    hr = IDispatch_Invoke(obj, id, &IID_NULL, LOCALE_USER_DEFAULT, flags, &params, result, &info, NULL);
    if (hr == DISP_E_EXCEPTION)
    {
        if (info.bstrDescription) printf("      %ls\n", info.bstrDescription);
        if (info.scode) hr = info.scode;
    }
    return hr;
}

static int check(const char *step, HRESULT hr)
{
    printf("%s %s", SUCCEEDED(hr) ? "PASS" : "FAIL", step);
    if (FAILED(hr)) { printf(" (0x%08lx)", (unsigned long)hr); failed = 1; }
    printf("\n");
    return SUCCEEDED(hr);
}

static IDispatch *create(const WCHAR *progid)
{
    IDispatch *obj = NULL;
    CLSID clsid;
    char step[80];
    HRESULT hr = CLSIDFromProgID(progid, &clsid);

    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&obj);
    snprintf(step, sizeof(step), "create %ls", progid);
    check(step, hr);
    return obj;
}

static VARIANT str(const WCHAR *s)
{
    VARIANT v;
    V_VT(&v) = VT_BSTR;
    V_BSTR(&v) = SysAllocString(s);
    return v;
}

static VARIANT num(int n)
{
    VARIANT v;
    V_VT(&v) = VT_I4;
    V_I4(&v) = n;
    return v;
}

static int execute(IDispatch *connection, const WCHAR *sql)
{
    VARIANT text = str(sql);
    char step[160];

    snprintf(step, sizeof(step), "%ls", sql);
    return check(step, invoke(connection, L"Execute", DISPATCH_METHOD, NULL, 1, &text));
}

/* Walks a Recordset of SQL as programs do: EOF, Fields, MoveNext. */
static int rows(IDispatch *connection, const WCHAR *sql, BOOL print)
{
    IDispatch *set = create(L"ADODB.Recordset");
    VARIANT source = str(sql), active, cursor = num(3), lock = num(1), eof, fields, value, index = num(0);
    int count = 0;

    if (!set) return -1;
    V_VT(&active) = VT_DISPATCH;
    V_DISPATCH(&active) = connection;
    if (!check("Recordset.Open", invoke(set, L"Open", DISPATCH_METHOD, NULL, 4, &source, &active, &cursor, &lock)))
        return -1;
    for (;;)
    {
        if (FAILED(invoke(set, L"EOF", DISPATCH_PROPERTYGET, &eof, 0))) { check("Recordset.EOF", E_FAIL); return -1; }
        if (V_BOOL(&eof)) break;
        if (print && SUCCEEDED(invoke(set, L"Fields", DISPATCH_PROPERTYGET, &fields, 0)) &&
            SUCCEEDED(invoke(V_DISPATCH(&fields), L"Item", DISPATCH_PROPERTYGET, &value, 1, &index)))
        {
            VARIANT text;
            if (SUCCEEDED(invoke(V_DISPATCH(&value), L"Value", DISPATCH_PROPERTYGET, &text, 0)) &&
                SUCCEEDED(VariantChangeType(&text, &text, 0, VT_BSTR)))
                printf("      %ls\n", V_BSTR(&text));
        }
        count++;
        if (!check("Recordset.MoveNext", invoke(set, L"MoveNext", DISPATCH_METHOD, NULL, 0))) return -1;
    }
    invoke(set, L"Close", DISPATCH_METHOD, NULL, 0);
    return count;
}

int wmain(int argc, WCHAR **argv)
{
    BOOL reading = argc > 2 && !wcscmp(argv[1], L"--read");
    const WCHAR *file = reading ? argv[2] : argc > 1 ? argv[1] : L"jet-probe.mdb";
    WCHAR source[1024];
    IDispatch *catalog, *connection;
    VARIANT string;

    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitialize(NULL);
    _snwprintf(source, 1023, L"Provider=Microsoft.Jet.OLEDB.4.0;Data Source=%ls", file);
    string = str(source);
    if (!reading)
    {
        DeleteFileW(file);
        catalog = create(L"ADOX.Catalog");
        if (!catalog || !check("Catalog.Create", invoke(catalog, L"Create", DISPATCH_METHOD, NULL, 1, &string)))
            return 1;
        IDispatch_Release(catalog);
    }
    connection = create(L"ADODB.Connection");
    if (!connection || !check("Connection.Open", invoke(connection, L"Open", DISPATCH_METHOD, NULL, 1, &string)))
        return 1;
    if (reading)
    {
        /* adSchemaTables; the third column is the table's name */
        VARIANT schema = num(20), result, eof, fields, field, value, index = num(2), type_index = num(3), type;
        if (!check("Connection.OpenSchema", invoke(connection, L"OpenSchema", DISPATCH_METHOD, &result, 1, &schema)))
            return 1;
        while (SUCCEEDED(invoke(V_DISPATCH(&result), L"EOF", DISPATCH_PROPERTYGET, &eof, 0)) && !V_BOOL(&eof))
        {
            invoke(V_DISPATCH(&result), L"Fields", DISPATCH_PROPERTYGET, &fields, 0);
            invoke(V_DISPATCH(&fields), L"Item", DISPATCH_PROPERTYGET, &field, 1, &type_index);
            invoke(V_DISPATCH(&field), L"Value", DISPATCH_PROPERTYGET, &type, 0);
            invoke(V_DISPATCH(&fields), L"Item", DISPATCH_PROPERTYGET, &field, 1, &index);
            invoke(V_DISPATCH(&field), L"Value", DISPATCH_PROPERTYGET, &value, 0);
            if (V_VT(&type) == VT_BSTR && !wcscmp(V_BSTR(&type), L"TABLE"))
            {
                WCHAR sql[512];
                _snwprintf(sql, 511, L"SELECT * FROM [%ls]", V_BSTR(&value));
                printf("      %ls: %d rows\n", V_BSTR(&value), rows(connection, sql, FALSE));
            }
            invoke(V_DISPATCH(&result), L"MoveNext", DISPATCH_METHOD, NULL, 0);
        }
    }
    else
    {
        execute(connection, L"CREATE TABLE parts (name TEXT(40), price CURRENCY)");
        execute(connection, L"INSERT INTO parts VALUES ('Gear', 2.5)");
        execute(connection, L"INSERT INTO parts VALUES ('Spring', 0.75)");
        if (rows(connection, L"SELECT name FROM parts ORDER BY name", TRUE) != 2) check("two rows read", E_FAIL);
        else check("two rows read", S_OK);
    }
    check("Connection.Close", invoke(connection, L"Close", DISPATCH_METHOD, NULL, 0));
    return failed;
}
