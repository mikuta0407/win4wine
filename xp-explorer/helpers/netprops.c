/* A network connection's Properties, as XP's Network Connections folder shows
 * them: XP's own pages from the user's XP files (C:\xp\tray, extracted from
 * their ISO), filled from and saved to the connection's NetworkManager
 * profile through the session's settings helper (session/settings.py
 * ipv4-get and ipv4-set, WIN4WINE_SETTINGS).
 *
 *   netshell.dll 16004  the connection's General page: its adapter, the
 *                       items it uses (named from XP's network INFs) and
 *                       their descriptions
 *   netcfgx.dll  2323   Internet Protocol (TCP/IP) Properties, General
 *                2308   Advanced TCP/IP Settings: IP Settings, with 2310
 *                       (an address) and 2309 (a gateway)
 *                2322   Advanced TCP/IP Settings: DNS, with 2304 (a server)
 *
 * As on XP, the TCP/IP pages keep their changes until the connection's
 * Properties are closed with OK, which saves them; NetworkManager asks for
 * an administrator's password then (polkit, the session's agent). The checks
 * and their messages are XP's (netcfgx.dll's strings).
 *
 * Not linked: the items' check boxes, Install and Uninstall (the Linux
 * system has them all), Configure (the adapter's driver), the notification
 * icon check box (the tray shows the connection that has the default
 * route), the Alternate Configuration, WINS and Options pages, and the DNS
 * page's settings for all connections (DNS suffix search, registration).
 *
 * Part of xptray.c, whose helpers it uses (spawn, capture, xp_text). */

#include <ctype.h>

#define NETPROPS_ADDRESSES 8
#define NETPROPS_SUFFIXES  8

typedef struct
{
    DWORD ip, mask;
} NETPROPS_ADDRESS;

typedef struct
{
    DWORD ip;
    int metric;              /* 0: automatic */
} NETPROPS_GATEWAY;

typedef struct
{
    WCHAR uuid[40], name[128], device[64];
    BOOL dhcp, dns_auto, active, changed;
    NETPROPS_ADDRESS address[NETPROPS_ADDRESSES];
    NETPROPS_GATEWAY gateway[NETPROPS_ADDRESSES];
    DWORD dns[NETPROPS_ADDRESSES];
    WCHAR suffix[NETPROPS_SUFFIXES][128];
    int addresses, gateways, servers, suffixes, metric;
} NETPROPS;

static NETPROPS props;
static HWND props_sheet, props_general;
static BOOL props_ready;     /* the General page is filled: its check boxes stay */

/* Network byte order kept out: an address is a DWORD as IPM_GETADDRESS gives it. */
static BOOL parse_ip(const char *text, DWORD *ip)
{
    unsigned a, b, c, d;
    char end;
    if (sscanf(text, "%u.%u.%u.%u%c", &a, &b, &c, &d, &end) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
        return FALSE;
    *ip = a << 24 | b << 16 | c << 8 | d;
    return TRUE;
}

static void ip_text(DWORD ip, WCHAR *out, size_t size)
{
    swprintf(out, size, L"%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255),
             (unsigned)(ip & 255));
}

static DWORD prefix_mask(unsigned length)
{
    return length ? (length >= 32 ? 0xffffffff : ~(0xffffffffu >> length)) : 0;
}

/* A contiguous mask's length, or -1. */
static int mask_length(DWORD mask)
{
    int length = 0;
    while (length < 32 && mask & (0x80000000u >> length)) length++;
    return prefix_mask(length) == mask ? length : -1;
}

/* The mask of the address's class, which XP fills in for a new address. */
static DWORD class_mask(DWORD ip)
{
    unsigned first = ip >> 24;
    return first < 128 ? 0xff000000 : first < 192 ? 0xffff0000 : first < 224 ? 0xffffff00 : 0;
}

/* The settings helper with ARGUMENTS (quoted), waiting WAIT ms: its output,
 * then "status=N". */
static BOOL settings_run(const WCHAR *arguments, char *out, DWORD size, DWORD wait)
{
    WCHAR script[2048];
    swprintf(script, ARRAYSIZE(script), L"[ -n \"$WIN4WINE_SETTINGS\" ] || exit 9; \"$WIN4WINE_SETTINGS\" %ls; "
             L"echo \"status=$?\"", arguments);
    return capture_wait(script, out, size, wait);
}

static int settings_status(const char *out)
{
    const char *status = strstr(out, "status=");
    return status ? atoi(status + 7) : -1;
}

static BOOL netprops_load(void)
{
    char out[4096], *line, *context;
    WCHAR arguments[96], uuid[64];
    shell_quote_w(props.uuid, uuid, ARRAYSIZE(uuid));
    swprintf(arguments, ARRAYSIZE(arguments), L"ipv4-get %ls", uuid);
    if (!settings_run(arguments, out, sizeof(out), 15000) || settings_status(out)) return FALSE;
    props.addresses = props.gateways = props.servers = props.suffixes = 0;
    props.metric = -1;
    props.dns_auto = TRUE;
    for (line = strtok_s(out, "\n", &context); line; line = strtok_s(NULL, "\n", &context))
    {
        char *value = strchr(line, '=');
        DWORD ip;
        if (!value) continue;
        *value++ = 0;
        if (!strcmp(line, "method")) props.dhcp = strcmp(value, "manual") != 0;
        else if (!strcmp(line, "address") && props.addresses < NETPROPS_ADDRESSES)
        {
            char *length = strchr(value, '/');
            if (length) *length++ = 0;
            if (!parse_ip(value, &ip)) continue;
            props.address[props.addresses].ip = ip;
            props.address[props.addresses++].mask = length ? prefix_mask(atoi(length)) : class_mask(ip);
        }
        else if (!strcmp(line, "gateway") && props.gateways < NETPROPS_ADDRESSES)
        {
            char *metric = strchr(value, '/');
            if (metric) *metric++ = 0;
            if (!parse_ip(value, &ip)) continue;
            props.gateway[props.gateways].ip = ip;
            props.gateway[props.gateways++].metric = metric ? atoi(metric) : 0;
        }
        else if (!strcmp(line, "dns") && props.servers < NETPROPS_ADDRESSES && parse_ip(value, &ip))
            props.dns[props.servers++] = ip;
        else if (!strcmp(line, "dns-auto")) props.dns_auto = atoi(value) != 0;
        else if (!strcmp(line, "search") && props.suffixes < NETPROPS_SUFFIXES)
            MultiByteToWideChar(CP_UTF8, 0, value, -1, props.suffix[props.suffixes++], 128);
        else if (!strcmp(line, "metric")) props.metric = atoi(value);
        else if (!strcmp(line, "device")) MultiByteToWideChar(CP_UTF8, 0, value, -1, props.device, 64);
        else if (!strcmp(line, "active")) props.active = atoi(value) != 0;
    }
    /* XP takes the DNS servers from DHCP only while the address comes from it too. */
    if (!props.dhcp) props.dns_auto = FALSE;
    return TRUE;
}

static int netprops_save(void)
{
    WCHAR arguments[2048], ip[16], mask[16], uuid[64], suffix[300];
    char out[2048];
    size_t used;
    shell_quote_w(props.uuid, uuid, ARRAYSIZE(uuid));
    used = swprintf(arguments, ARRAYSIZE(arguments), L"ipv4-set %ls method=%ls dns-auto=%d metric=%d", uuid,
                    props.dhcp ? L"auto" : L"manual", props.dhcp && props.dns_auto, props.metric);
    for (int i = 0; !props.dhcp && i < props.addresses; i++)
    {
        ip_text(props.address[i].ip, ip, 16);
        used += swprintf(arguments + used, ARRAYSIZE(arguments) - used, L" address=%ls/%d", ip,
                         mask_length(props.address[i].mask));
    }
    for (int i = 0; !props.dhcp && i < props.gateways; i++)
    {
        ip_text(props.gateway[i].ip, ip, 16);
        if (props.gateway[i].metric) swprintf(mask, 16, L"/%d", props.gateway[i].metric);
        else mask[0] = 0;
        used += swprintf(arguments + used, ARRAYSIZE(arguments) - used, L" gateway=%ls%ls", ip, mask);
    }
    for (int i = 0; !props.dns_auto && i < props.servers; i++)
    {
        ip_text(props.dns[i], ip, 16);
        used += swprintf(arguments + used, ARRAYSIZE(arguments) - used, L" dns=%ls", ip);
    }
    for (int i = 0; i < props.suffixes; i++)
    {
        WCHAR argument[160];
        swprintf(argument, ARRAYSIZE(argument), L"search=%ls", props.suffix[i]);
        shell_quote_w(argument, suffix, ARRAYSIZE(suffix));
        used += swprintf(arguments + used, ARRAYSIZE(arguments) - used, L" %ls", suffix);
    }
    /* Long enough for the password prompt and the connection coming up again. */
    if (!settings_run(arguments, out, sizeof(out), 180000)) return -1;
    return settings_status(out);
}

/* XP's message box of netcfgx.dll's string ID, with up to three inserts. */
static void netprops_error(HWND owner, UINT id, const WCHAR *fallback, ...)
{
    WCHAR format[512], text[1024], title[128];
    HMODULE module = xp_module(L"netcfgx.dll");
    va_list args;
    if (!module || !LoadStringW(module, id, format, ARRAYSIZE(format))) lstrcpynW(format, fallback, ARRAYSIZE(format));
    va_start(args, fallback);
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_STRING, format, 0, 0, text, ARRAYSIZE(text), &args))
        lstrcpynW(text, format, ARRAYSIZE(text));
    va_end(args);
    xp_text(L"netcfgx.dll", 23001, L"Microsoft TCP/IP", title, ARRAYSIZE(title));
    MessageBoxW(owner, text, title, MB_OK | MB_ICONSTOP);
}

/* XP's checks of an address and its mask; the message's control gets the focus. */
static BOOL check_address(HWND dialog, DWORD ip, DWORD mask, int ip_control, int mask_control)
{
    unsigned first = ip >> 24;
    if (!ip)
    {
        netprops_error(dialog, 23003, L"The adapter requires at least one IP address. Please enter one.");
        SetFocus(GetDlgItem(dialog, ip_control));
        return FALSE;
    }
    if (!mask)
    {
        netprops_error(dialog, 23004, L"The address you entered is missing a subnet mask. Please add a subnet mask.");
        SetFocus(GetDlgItem(dialog, mask_control));
        return FALSE;
    }
    if (mask_length(mask) < 0)
    {
        netprops_error(dialog, 23066, L"The subnet mask entered is not valid. Subnet masks must be contiguous.");
        SetFocus(GetDlgItem(dialog, mask_control));
        return FALSE;
    }
    if (first == 127)
    {
        netprops_error(dialog, 23006, L"IP addresses starting with %1 are not valid because they are reserved for "
                       L"loop back addresses. Specify some other valid value between %2 and %3.", L"127", L"1", L"223");
        SetFocus(GetDlgItem(dialog, ip_control));
        return FALSE;
    }
    if (!first || first > 223)
    {
        WCHAR value[8];
        swprintf(value, 8, L"%u", first);
        netprops_error(dialog, 23007, L"%1 is not a valid entry. Please specify a value between %2 and %3 for the "
                       L"first field.", value, L"1", L"223");
        SetFocus(GetDlgItem(dialog, ip_control));
        return FALSE;
    }
    if (mask != 0xffffffff && (ip & ~mask) == ~mask)
    {
        netprops_error(dialog, 23084, L"The combination of IP address and subnet mask is invalid. All of the bits in "
                       L"the host address portion of the IP address are set to 1.");
        return FALSE;
    }
    if (mask != 0xffffffff && !(ip & ~mask))
    {
        netprops_error(dialog, 23085, L"The combination of IP address and subnet mask is invalid. All of the bits in "
                       L"the host address portion of the IP address are set to 0.");
        return FALSE;
    }
    if (!(ip & mask))
    {
        netprops_error(dialog, 23086, L"The combination of IP address and subnet mask is invalid. All of the bits in "
                       L"the network address portion of the IP address are set to 0.");
        return FALSE;
    }
    return TRUE;
}

static DWORD get_ip(HWND dialog, int control)
{
    DWORD ip = 0;
    if (SendDlgItemMessageW(dialog, control, IPM_ISBLANK, 0, 0)) return 0;
    SendDlgItemMessageW(dialog, control, IPM_GETADDRESS, 0, (LPARAM)&ip);
    return ip;
}

static void set_ip(HWND dialog, int control, DWORD ip)
{
    if (ip) SendDlgItemMessageW(dialog, control, IPM_SETADDRESS, 0, ip);
    else SendDlgItemMessageW(dialog, control, IPM_CLEARADDRESS, 0, 0);
}

/* ---- Advanced TCP/IP Settings ------------------------------------------- */

#define IDC_ADDRESSES       1016
#define IDC_GATEWAYS        1004
#define IDC_AUTO_METRIC     1030
#define IDC_METRIC          1029
#define IDC_DNS_SERVERS     1040
#define IDC_SUFFIX          1031

static NETPROPS advanced;   /* the Advanced pages' copy, kept when they close with OK */

static void list_columns(HWND list, UINT first, const WCHAR *first_fallback, UINT second, const WCHAR *second_fallback)
{
    LVCOLUMNW column = {.mask = LVCF_TEXT | LVCF_WIDTH};
    WCHAR text[64];
    RECT area;
    GetClientRect(list, &area);
    column.pszText = text;
    column.cx = area.right / 2;
    xp_text(L"netcfgx.dll", first, first_fallback, text, ARRAYSIZE(text));
    ListView_InsertColumn(list, 0, &column);
    column.cx = area.right - area.right / 2;
    xp_text(L"netcfgx.dll", second, second_fallback, text, ARRAYSIZE(text));
    ListView_InsertColumn(list, 1, &column);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT);
}

static void ip_settings_buttons(HWND dialog)
{
    HWND addresses = GetDlgItem(dialog, IDC_ADDRESSES), gateways = GetDlgItem(dialog, IDC_GATEWAYS);
    BOOL address = !advanced.dhcp && ListView_GetNextItem(addresses, -1, LVNI_SELECTED) >= 0;
    BOOL gateway = !advanced.dhcp && ListView_GetNextItem(gateways, -1, LVNI_SELECTED) >= 0;
    EnableWindow(GetDlgItem(dialog, 1017), !advanced.dhcp && advanced.addresses < NETPROPS_ADDRESSES);
    EnableWindow(GetDlgItem(dialog, 1018), address);
    EnableWindow(GetDlgItem(dialog, 1019), address);
    EnableWindow(GetDlgItem(dialog, 1020), !advanced.dhcp && advanced.gateways < NETPROPS_ADDRESSES);
    EnableWindow(GetDlgItem(dialog, 1021), gateway);
    EnableWindow(GetDlgItem(dialog, 1022), gateway);
}

static void ip_settings_fill(HWND dialog)
{
    HWND addresses = GetDlgItem(dialog, IDC_ADDRESSES), gateways = GetDlgItem(dialog, IDC_GATEWAYS);
    WCHAR text[64];
    ListView_DeleteAllItems(addresses);
    ListView_DeleteAllItems(gateways);
    if (advanced.dhcp)
    {
        LVITEMW item = {.mask = LVIF_TEXT, .pszText = text};
        xp_text(L"netcfgx.dll", 23012, L"DHCP Enabled", text, ARRAYSIZE(text));
        ListView_InsertItem(addresses, &item);
    }
    for (int i = 0; !advanced.dhcp && i < advanced.addresses; i++)
    {
        LVITEMW item = {.mask = LVIF_TEXT, .iItem = i, .pszText = text};
        ip_text(advanced.address[i].ip, text, 64);
        ListView_InsertItem(addresses, &item);
        ip_text(advanced.address[i].mask, text, 64);
        ListView_SetItemText(addresses, i, 1, text);
    }
    for (int i = 0; !advanced.dhcp && i < advanced.gateways; i++)
    {
        LVITEMW item = {.mask = LVIF_TEXT, .iItem = i, .pszText = text};
        ip_text(advanced.gateway[i].ip, text, 64);
        ListView_InsertItem(gateways, &item);
        if (advanced.gateway[i].metric) swprintf(text, 64, L"%d", advanced.gateway[i].metric);
        else xp_text(L"netcfgx.dll", 23087, L"Automatic", text, ARRAYSIZE(text));
        ListView_SetItemText(gateways, i, 1, text);
    }
    ip_settings_buttons(dialog);
}

/* The address dialog (2310): EDIT is the row, or -1 for a new one. */
static INT_PTR CALLBACK address_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    static int edit;
    if (message == WM_INITDIALOG)
    {
        edit = (int)lparam;
        if (edit >= 0)
        {
            set_ip(dialog, 1025, advanced.address[edit].ip);
            set_ip(dialog, 1026, advanced.address[edit].mask);
        }
        return TRUE;
    }
    if (message == WM_NOTIFY && ((NMHDR *)lparam)->idFrom == 1025 && ((NMHDR *)lparam)->code == IPN_FIELDCHANGED &&
        SendDlgItemMessageW(dialog, 1026, IPM_ISBLANK, 0, 0))
    {
        DWORD ip = get_ip(dialog, 1025);
        if (ip >> 24) set_ip(dialog, 1026, class_mask(ip));
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wparam) == IDOK)
    {
        DWORD ip = get_ip(dialog, 1025), mask = get_ip(dialog, 1026);
        if (!check_address(dialog, ip, mask, 1025, 1026)) return TRUE;
        for (int i = 0; i < advanced.addresses; i++)
            if (i != edit && advanced.address[i].ip == ip)
            {
                WCHAR text[16];
                ip_text(ip, text, 16);
                netprops_error(dialog, 23081, L"The IP address '%1' is already in the list.", text);
                return TRUE;
            }
        if (edit < 0) edit = advanced.addresses++;
        advanced.address[edit].ip = ip;
        advanced.address[edit].mask = mask;
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)
    {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

/* The gateway dialog (2309). */
static INT_PTR CALLBACK gateway_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    static int edit;
    switch (message)
    {
    case WM_INITDIALOG:
        edit = (int)lparam;
        CheckDlgButton(dialog, 1090, edit < 0 || !advanced.gateway[edit].metric ? BST_CHECKED : BST_UNCHECKED);
        if (edit >= 0)
        {
            set_ip(dialog, 1027, advanced.gateway[edit].ip);
            if (advanced.gateway[edit].metric) SetDlgItemInt(dialog, 1028, advanced.gateway[edit].metric, FALSE);
        }
        EnableWindow(GetDlgItem(dialog, 1028), !IsDlgButtonChecked(dialog, 1090));
        EnableWindow(GetDlgItem(dialog, 1091), !IsDlgButtonChecked(dialog, 1090));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wparam) == 1090)
        {
            EnableWindow(GetDlgItem(dialog, 1028), !IsDlgButtonChecked(dialog, 1090));
            EnableWindow(GetDlgItem(dialog, 1091), !IsDlgButtonChecked(dialog, 1090));
        }
        else if (LOWORD(wparam) == IDOK)
        {
            DWORD ip = get_ip(dialog, 1027);
            BOOL number;
            int metric = IsDlgButtonChecked(dialog, 1090) ? 0 : (int)GetDlgItemInt(dialog, 1028, &number, FALSE);
            if (!ip) return TRUE;
            if (!IsDlgButtonChecked(dialog, 1090) && (!number || metric < 1 || metric > 9999))
            {
                netprops_error(dialog, 23063, L"Enter a metric between 1 and %1.", L"9999");
                SetFocus(GetDlgItem(dialog, 1028));
                return TRUE;
            }
            for (int i = 0; i < advanced.gateways; i++)
                if (i != edit && advanced.gateway[i].ip == ip)
                {
                    WCHAR text[16];
                    ip_text(ip, text, 16);
                    netprops_error(dialog, 23082, L"The default gateway '%1' is already in the list.", text);
                    return TRUE;
                }
            if (edit < 0) edit = advanced.gateways++;
            advanced.gateway[edit].ip = ip;
            advanced.gateway[edit].metric = metric;
            EndDialog(dialog, IDOK);
        }
        else if (LOWORD(wparam) == IDCANCEL) EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static void remove_row(void *array, size_t item, int *count, int row)
{
    if (row < 0 || row >= *count) return;
    memmove((char *)array + row * item, (char *)array + (row + 1) * item, (*count - row - 1) * item);
    (*count)--;
}

static INT_PTR CALLBACK ip_settings_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    HMODULE netcfgx = xp_module(L"netcfgx.dll");
    switch (message)
    {
    case WM_INITDIALOG:
        list_columns(GetDlgItem(dialog, IDC_ADDRESSES), 23009, L"IP address", 23010, L"Subnet mask");
        list_columns(GetDlgItem(dialog, IDC_GATEWAYS), 23064, L"Gateway", 23062, L"Metric");
        CheckDlgButton(dialog, IDC_AUTO_METRIC, advanced.metric < 0 ? BST_CHECKED : BST_UNCHECKED);
        if (advanced.metric >= 0) SetDlgItemInt(dialog, IDC_METRIC, advanced.metric, FALSE);
        EnableWindow(GetDlgItem(dialog, IDC_METRIC), advanced.metric >= 0);
        EnableWindow(GetDlgItem(dialog, 1073), advanced.metric >= 0);
        ip_settings_fill(dialog);
        return TRUE;
    case WM_NOTIFY:
    {
        NMHDR *header = (NMHDR *)lparam;
        if (header->code == LVN_ITEMCHANGED)
        {
            ip_settings_buttons(dialog);
            return TRUE;
        }
        if (header->code == PSN_KILLACTIVE)
        {
            BOOL number;
            int metric = (int)GetDlgItemInt(dialog, IDC_METRIC, &number, FALSE);
            if (!IsDlgButtonChecked(dialog, IDC_AUTO_METRIC) && (!number || metric < 1 || metric > 9999))
            {
                netprops_error(dialog, 23063, L"Enter a metric between 1 and %1.", L"9999");
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, TRUE);
                return TRUE;
            }
            if (!advanced.dhcp && !advanced.addresses)
            {
                netprops_error(dialog, 23003, L"The adapter requires at least one IP address. Please enter one.");
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, TRUE);
                return TRUE;
            }
            advanced.metric = IsDlgButtonChecked(dialog, IDC_AUTO_METRIC) ? -1 : metric;
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, FALSE);
            return TRUE;
        }
        return FALSE;
    }
    case WM_COMMAND:
    {
        HWND addresses = GetDlgItem(dialog, IDC_ADDRESSES), gateways = GetDlgItem(dialog, IDC_GATEWAYS);
        int address = ListView_GetNextItem(addresses, -1, LVNI_SELECTED);
        int gateway = ListView_GetNextItem(gateways, -1, LVNI_SELECTED);
        switch (LOWORD(wparam))
        {
        case 1017: DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2310), dialog, address_proc, -1); break;
        case 1018: if (address >= 0) DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2310), dialog, address_proc, address); break;
        case 1019: remove_row(advanced.address, sizeof(*advanced.address), &advanced.addresses, address); break;
        case 1020: DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2309), dialog, gateway_proc, -1); break;
        case 1021: if (gateway >= 0) DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2309), dialog, gateway_proc, gateway); break;
        case 1022: remove_row(advanced.gateway, sizeof(*advanced.gateway), &advanced.gateways, gateway); break;
        case IDC_AUTO_METRIC:
            EnableWindow(GetDlgItem(dialog, IDC_METRIC), !IsDlgButtonChecked(dialog, IDC_AUTO_METRIC));
            EnableWindow(GetDlgItem(dialog, 1073), !IsDlgButtonChecked(dialog, IDC_AUTO_METRIC));
            return TRUE;
        default:
            return FALSE;
        }
        ip_settings_fill(dialog);
        return TRUE;
    }
    }
    return FALSE;
}

/* The DNS server dialog (2304): LPARAM is the row, or -1 for a new one. */
static INT_PTR CALLBACK dns_server_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    static int edit;
    if (message == WM_INITDIALOG)
    {
        edit = (int)lparam;
        if (edit >= 0) set_ip(dialog, 1055, advanced.dns[edit]);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wparam) == IDOK)
    {
        DWORD ip = get_ip(dialog, 1055);
        if (!ip) return TRUE;
        for (int i = 0; i < advanced.servers; i++)
            if (i != edit && advanced.dns[i] == ip)
            {
                WCHAR text[16];
                ip_text(ip, text, 16);
                netprops_error(dialog, 23078, L"The DNS server '%1' is already in the list.", text);
                return TRUE;
            }
        if (edit < 0) edit = advanced.servers++;
        advanced.dns[edit] = ip;
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)
    {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static void dns_fill(HWND dialog, int select)
{
    HWND list = GetDlgItem(dialog, IDC_DNS_SERVERS);
    WCHAR text[16];
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (int i = 0; !advanced.dns_auto && i < advanced.servers; i++)
    {
        ip_text(advanced.dns[i], text, 16);
        /* In the order of use: the template's list box sorts what LB_ADDSTRING adds. */
        SendMessageW(list, LB_INSERTSTRING, -1, (LPARAM)text);
    }
    if (select >= 0) SendMessageW(list, LB_SETCURSEL, select, 0);
    select = (int)SendMessageW(list, LB_GETCURSEL, 0, 0);
    EnableWindow(GetDlgItem(dialog, 1041), !advanced.dns_auto && advanced.servers < NETPROPS_ADDRESSES);
    EnableWindow(GetDlgItem(dialog, 1042), select >= 0);
    EnableWindow(GetDlgItem(dialog, 1043), select >= 0);
    EnableWindow(GetDlgItem(dialog, 1044), select > 0);
    EnableWindow(GetDlgItem(dialog, 1045), select >= 0 && select < advanced.servers - 1);
}

static INT_PTR CALLBACK dns_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    HMODULE netcfgx = xp_module(L"netcfgx.dll");
    switch (message)
    {
    case WM_INITDIALOG:
    {
        /* The arrows are XP's icons; with them the buttons show nothing else. */
        static const struct { int control, icon; } arrows[] = {{1044, 101}, {1045, 102}, {1053, 101}, {1054, 102}};
        for (unsigned i = 0; i < ARRAYSIZE(arrows); i++)
        {
            HICON icon = LoadImageW(netcfgx, MAKEINTRESOURCEW(arrows[i].icon), IMAGE_ICON, 16, 16, 0);
            if (icon) SendDlgItemMessageW(dialog, arrows[i].control, BM_SETIMAGE, IMAGE_ICON, (LPARAM)icon);
        }
        /* The settings for all connections are XP's defaults, which Linux has no place for. */
        CheckRadioButton(dialog, 1046, 1048, 1046);
        CheckDlgButton(dialog, 1047, BST_CHECKED);
        CheckDlgButton(dialog, 1057, BST_CHECKED);
        for (int id = 1046; id <= 1054; id++) EnableWindow(GetDlgItem(dialog, id), FALSE);
        EnableWindow(GetDlgItem(dialog, 1057), FALSE);
        EnableWindow(GetDlgItem(dialog, 1058), FALSE);
        SetDlgItemTextW(dialog, IDC_SUFFIX, advanced.suffixes ? advanced.suffix[0] : L"");
        SendDlgItemMessageW(dialog, IDC_SUFFIX, EM_LIMITTEXT, 127, 0);
        dns_fill(dialog, 0);
        return TRUE;
    }
    case WM_COMMAND:
    {
        int row = (int)SendDlgItemMessageW(dialog, IDC_DNS_SERVERS, LB_GETCURSEL, 0, 0);
        switch (LOWORD(wparam))
        {
        case IDC_DNS_SERVERS:
            if (HIWORD(wparam) == LBN_SELCHANGE) dns_fill(dialog, row);
            else if (HIWORD(wparam) == LBN_DBLCLK && row >= 0 &&
                     DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2304), dialog, dns_server_proc, row) == IDOK)
                dns_fill(dialog, row);
            return TRUE;
        case 1041:
            if (DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2304), dialog, dns_server_proc, -1) == IDOK)
                dns_fill(dialog, advanced.servers - 1);
            return TRUE;
        case 1042:
            if (row >= 0 && DialogBoxParamW(netcfgx, MAKEINTRESOURCEW(2304), dialog, dns_server_proc, row) == IDOK)
                dns_fill(dialog, row);
            return TRUE;
        case 1043:
            remove_row(advanced.dns, sizeof(*advanced.dns), &advanced.servers, row);
            dns_fill(dialog, min(row, advanced.servers - 1));
            return TRUE;
        case 1044:
        case 1045:
        {
            int other = LOWORD(wparam) == 1044 ? row - 1 : row + 1;
            if (row < 0 || other < 0 || other >= advanced.servers) return TRUE;
            DWORD swap = advanced.dns[row];
            advanced.dns[row] = advanced.dns[other];
            advanced.dns[other] = swap;
            dns_fill(dialog, other);
            return TRUE;
        }
        }
        return FALSE;
    }
    case WM_NOTIFY:
        if (((NMHDR *)lparam)->code == PSN_KILLACTIVE)
        {
            WCHAR suffix[128];
            char check[256];
            GetDlgItemTextW(dialog, IDC_SUFFIX, suffix, ARRAYSIZE(suffix));
            WideCharToMultiByte(CP_UTF8, 0, suffix, -1, check, sizeof(check), NULL, NULL);
            /* A DNS name: letters, digits, hyphens and dots, as the helper takes it. */
            for (char *c = check; *c; c++)
                if (!isalnum((unsigned char)*c) && *c != '-' && *c != '.')
                {
                    netprops_error(dialog, 23067, L"The DNS domain name '%1' is not valid.", suffix);
                    SetWindowLongPtrW(dialog, DWLP_MSGRESULT, TRUE);
                    return TRUE;
                }
            if (suffix[0])
            {
                if (!advanced.suffixes) advanced.suffixes = 1;
                lstrcpynW(advanced.suffix[0], suffix, 128);
            }
            else remove_row(advanced.suffix, sizeof(*advanced.suffix), &advanced.suffixes, 0);
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, FALSE);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

/* Advanced TCP/IP Settings over the General page's values: whether OK closed it. */
static BOOL show_advanced(HWND owner)
{
    HMODULE netcfgx = xp_module(L"netcfgx.dll");
    PROPSHEETPAGEW pages[2] = {{0}};
    PROPSHEETHEADERW header = {0};
    WCHAR title[128];
    advanced = props;
    for (int i = 0; i < 2; i++)
    {
        pages[i].dwSize = sizeof(pages[i]);
        pages[i].hInstance = netcfgx;
    }
    pages[0].pszTemplate = MAKEINTRESOURCEW(2308);
    pages[0].pfnDlgProc = ip_settings_proc;
    pages[1].pszTemplate = MAKEINTRESOURCEW(2322);
    pages[1].pfnDlgProc = dns_proc;
    xp_text(L"netcfgx.dll", 23024, L"Advanced TCP/IP Settings", title, ARRAYSIZE(title));
    header.dwSize = sizeof(header);
    header.dwFlags = PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW | PSH_NOCONTEXTHELP;
    header.hwndParent = owner;
    header.hInstance = netcfgx;
    header.pszCaption = title;
    header.nPages = 2;
    header.ppsp = pages;
    if (PropertySheetW(&header) <= 0) return FALSE;
    props = advanced;
    return TRUE;
}

/* ---- Internet Protocol (TCP/IP) Properties ------------------------------ */

static void tcpip_enable(HWND dialog)
{
    BOOL manual = IsDlgButtonChecked(dialog, 1001) == BST_CHECKED;
    if (manual) CheckRadioButton(dialog, 1009, 1010, 1010);
    for (int id = 1002; id <= 1007; id++) EnableWindow(GetDlgItem(dialog, id), manual);
    EnableWindow(GetDlgItem(dialog, 1009), !manual);
    BOOL servers = IsDlgButtonChecked(dialog, 1010) == BST_CHECKED;
    for (int id = 1011; id <= 1014; id++) EnableWindow(GetDlgItem(dialog, id), servers);
}

static void tcpip_fill(HWND dialog)
{
    CheckRadioButton(dialog, 1000, 1001, props.dhcp ? 1000 : 1001);
    CheckRadioButton(dialog, 1009, 1010, props.dns_auto ? 1009 : 1010);
    set_ip(dialog, 1002, !props.dhcp && props.addresses ? props.address[0].ip : 0);
    set_ip(dialog, 1003, !props.dhcp && props.addresses ? props.address[0].mask : 0);
    set_ip(dialog, 1004, !props.dhcp && props.gateways ? props.gateway[0].ip : 0);
    set_ip(dialog, 1011, !props.dns_auto && props.servers ? props.dns[0] : 0);
    set_ip(dialog, 1012, !props.dns_auto && props.servers > 1 ? props.dns[1] : 0);
    tcpip_enable(dialog);
}

/* The page's values into PROPS, checked as XP checks them. */
static BOOL tcpip_take(HWND dialog, BOOL check)
{
    BOOL manual = IsDlgButtonChecked(dialog, 1001) == BST_CHECKED;
    DWORD ip = get_ip(dialog, 1002), mask = get_ip(dialog, 1003), gateway = get_ip(dialog, 1004);
    DWORD preferred = get_ip(dialog, 1011), alternate = get_ip(dialog, 1012);
    if (check && manual && !check_address(dialog, ip, mask, 1002, 1003)) return FALSE;
    if (check && preferred && preferred == alternate)
    {
        netprops_error(dialog, 23083, L"The alternate DNS server is the same as the preferred DNS server.");
        SetFocus(GetDlgItem(dialog, 1012));
        return FALSE;
    }
    props.dhcp = !manual;
    if (manual)
    {
        /* The first address and gateway are the page's; the others stay. */
        if (!props.addresses) props.addresses = 1;
        props.address[0].ip = ip;
        props.address[0].mask = mask;
        if (gateway)
        {
            if (!props.gateways) props.gateway[props.gateways++].metric = 0;
            props.gateway[0].ip = gateway;
        }
        else remove_row(props.gateway, sizeof(*props.gateway), &props.gateways, 0);
    }
    props.dns_auto = !manual && IsDlgButtonChecked(dialog, 1009) == BST_CHECKED;
    if (!props.dns_auto)
    {
        /* The two servers are the list's first two; the others stay. */
        DWORD rest[NETPROPS_ADDRESSES];
        int count = 0, others = max(0, props.servers - 2);
        memcpy(rest, props.dns + min(props.servers, 2), others * sizeof(DWORD));
        if (preferred) props.dns[count++] = preferred;
        if (alternate) props.dns[count++] = alternate;
        memcpy(props.dns + count, rest, others * sizeof(DWORD));
        props.servers = count + others;
    }
    return TRUE;
}

static INT_PTR CALLBACK tcpip_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
    case WM_INITDIALOG:
        tcpip_fill(dialog);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wparam))
        {
        case 1000:
        case 1001:
        case 1009:
        case 1010:
            tcpip_enable(dialog);
            return TRUE;
        case 1015:
            if (tcpip_take(dialog, FALSE) && show_advanced(dialog)) tcpip_fill(dialog);
            return TRUE;
        }
        return FALSE;
    case WM_NOTIFY:
    {
        NMHDR *header = (NMHDR *)lparam;
        if (header->idFrom == 1002 && header->code == IPN_FIELDCHANGED &&
            SendDlgItemMessageW(dialog, 1003, IPM_ISBLANK, 0, 0))
        {
            DWORD ip = get_ip(dialog, 1002);
            if (ip >> 24) set_ip(dialog, 1003, class_mask(ip));
            return TRUE;
        }
        if (header->code == PSN_KILLACTIVE)
        {
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, !tcpip_take(dialog, TRUE));
            return TRUE;
        }
        if (header->code == PSN_APPLY)
        {
            props.changed = TRUE;
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
        }
        return FALSE;
    }
    }
    return FALSE;
}

/* The protocol's name, as XP's network INF names it, and the page's title. */
static void inf_string(const WCHAR *file, const char *key, const WCHAR *fallback, WCHAR *out, int size)
{
    WCHAR path[MAX_PATH];
    char *data = NULL, *text, *line, *context;
    HANDLE handle;
    DWORD length = 0, done = 0;
    lstrcpynW(out, fallback, size);
    xp_path(file, path);
    handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) return;
    length = GetFileSize(handle, NULL);
    if (length != INVALID_FILE_SIZE && length < 1 << 20 && (data = malloc(length + 2)))
        ReadFile(handle, data, length, &done, NULL);
    CloseHandle(handle);
    if (!data) return;
    data[done] = data[done + 1] = 0;
    /* XP's INFs are in UTF-16 (with a BOM) or in the system's ANSI code page. */
    if (done >= 2 && (BYTE)data[0] == 0xff && (BYTE)data[1] == 0xfe)
    {
        int bytes = WideCharToMultiByte(CP_UTF8, 0, (WCHAR *)(data + 2), (done - 2) / 2, NULL, 0, NULL, NULL);
        text = malloc(bytes + 1);
        if (text) text[WideCharToMultiByte(CP_UTF8, 0, (WCHAR *)(data + 2), (done - 2) / 2, text, bytes, NULL, NULL)] = 0;
    }
    else
    {
        int chars = MultiByteToWideChar(CP_ACP, 0, data, done, NULL, 0);
        WCHAR *wide = malloc((chars + 1) * sizeof(WCHAR));
        text = NULL;
        if (wide)
        {
            MultiByteToWideChar(CP_ACP, 0, data, done, wide, chars);
            int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, chars, NULL, 0, NULL, NULL);
            if ((text = malloc(bytes + 1))) text[WideCharToMultiByte(CP_UTF8, 0, wide, chars, text, bytes, NULL, NULL)] = 0;
            free(wide);
        }
    }
    free(data);
    if (!text) return;
    for (line = strtok_s(text, "\r\n", &context); line; line = strtok_s(NULL, "\r\n", &context))
    {
        char *start = line, *end;
        while (*start == ' ' || *start == '\t') start++;
        if (_strnicmp(start, key, strlen(key))) continue;
        start += strlen(key);
        while (*start == ' ' || *start == '\t') start++;
        if (*start++ != '=') continue;
        while (*start == ' ' || *start == '\t') start++;
        if (*start == '"') start++;
        end = start + strlen(start);
        while (end > start && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '"')) end--;
        *end = 0;
        MultiByteToWideChar(CP_UTF8, 0, start, -1, out, size);
        break;
    }
    free(text);
}

static void tcpip_name(WCHAR *out, int size)
{
    inf_string(L"nettcpip.inf", "MS_TCPIP.DisplayName", L"Internet Protocol (TCP/IP)", out, size);
}

static void show_tcpip(HWND owner)
{
    HMODULE netcfgx = xp_module(L"netcfgx.dll");
    PROPSHEETPAGEW page = {0};
    PROPSHEETHEADERW header = {0};
    WCHAR name[96], title[160];
    NETPROPS saved = props;
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_INTERNET_CLASSES | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&controls);
    page.dwSize = sizeof(page);
    page.hInstance = netcfgx;
    page.pszTemplate = MAKEINTRESOURCEW(2323);
    page.pfnDlgProc = tcpip_proc;
    tcpip_name(name, ARRAYSIZE(name));
    xp_text(L"netshell.dll", 1057, L"%1 Properties", title, ARRAYSIZE(title), name);
    header.dwSize = sizeof(header);
    header.dwFlags = PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW | PSH_NOCONTEXTHELP;
    header.hwndParent = owner;
    header.hInstance = netcfgx;
    header.pszCaption = title;
    header.nPages = 1;
    header.ppsp = &page;
    if (PropertySheetW(&header) <= 0)
        props = saved;
    else if (props.changed && props_sheet)
    {
        /* As XP's, the connection's Cancel becomes Close: the change is made on OK. */
        PropSheet_CancelToClose(props_sheet);
    }
}

/* ---- The connection's Properties ---------------------------------------- */

#define IDC_ITEMS       15007
#define IDC_ITEM_TEXT   15020
#define IDC_PROPERTIES  15011

static const struct
{
    const WCHAR *inf;
    const char *key;
    const WCHAR *fallback;
    UINT help;
} props_items[] = {
    { L"netmscli.inf", "MSClient_Desc", L"Client for Microsoft Networks", 50002 },
    { L"netserv.inf", "MSServer_Desc", L"File and Printer Sharing for Microsoft Networks", 50003 },
    { L"netpschd.inf", "PSched_Desc", L"QoS Packet Scheduler", 50015 },
    { L"nettcpip.inf", "MS_TCPIP.DisplayName", L"Internet Protocol (TCP/IP)", 50001 },
};

static INT_PTR CALLBACK props_general_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
    case WM_INITDIALOG:
    {
        HWND list = GetDlgItem(dialog, IDC_ITEMS);
        LVCOLUMNW column = {.mask = LVCF_WIDTH};
        WCHAR text[160], device[80], script[256];
        char out[512] = "";
        RECT area;
        props_general = dialog;
        props_ready = FALSE;
        /* The adapter, as NetworkManager names it, then its interface. */
        shell_quote_w(props.device, device, ARRAYSIZE(device));
        swprintf(script, ARRAYSIZE(script), L"nmcli -g GENERAL.VENDOR,GENERAL.PRODUCT device show %ls 2>/dev/null "
                 L"| tr '\\n' ' '", device);
        if (props.device[0]) capture(script, out, sizeof(out));
        for (char *end = out + strlen(out); end > out && end[-1] == ' '; ) *--end = 0;
        MultiByteToWideChar(CP_UTF8, 0, out, -1, text, ARRAYSIZE(text));
        if (!text[0]) lstrcpynW(text, props.device[0] ? props.device : props.name, ARRAYSIZE(text));
        SetDlgItemTextW(dialog, 15003, text);
        /* The adapter's icon; the template has it hidden. */
        SendDlgItemMessageW(dialog, 16006, STM_SETICON, (WPARAM)xp_icon(4), 0);
        ShowWindow(GetDlgItem(dialog, 16006), SW_SHOW);
        EnableWindow(GetDlgItem(dialog, 15031), FALSE);
        EnableWindow(GetDlgItem(dialog, 15008), FALSE);
        EnableWindow(GetDlgItem(dialog, 15012), FALSE);
        EnableWindow(GetDlgItem(dialog, 15001), FALSE);
        GetClientRect(list, &area);
        column.cx = area.right;
        ListView_InsertColumn(list, 0, &column);
        ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES);
        for (unsigned i = 0; i < ARRAYSIZE(props_items); i++)
        {
            LVITEMW item = {.mask = LVIF_TEXT | LVIF_PARAM, .iItem = i, .pszText = text, .lParam = i};
            inf_string(props_items[i].inf, props_items[i].key, props_items[i].fallback, text, ARRAYSIZE(text));
            ListView_InsertItem(list, &item);
            ListView_SetCheckState(list, i, TRUE);
        }
        ListView_SetItemState(list, ARRAYSIZE(props_items) - 1, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        props_ready = TRUE;
        return TRUE;
    }
    case WM_NOTIFY:
    {
        NMHDR *header = (NMHDR *)lparam;
        if (header->idFrom == IDC_ITEMS && header->code == LVN_ITEMCHANGING)
        {
            NMLISTVIEW *change = (NMLISTVIEW *)lparam;
            /* The items stay checked: the Linux system has them all. */
            BOOL check = props_ready && (change->uChanged & LVIF_STATE) &&
                         ((change->uNewState ^ change->uOldState) & LVIS_STATEIMAGEMASK);
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, check);
            return TRUE;
        }
        if (header->idFrom == IDC_ITEMS && header->code == LVN_ITEMCHANGED)
        {
            int row = ListView_GetNextItem(GetDlgItem(dialog, IDC_ITEMS), -1, LVNI_SELECTED);
            WCHAR text[512] = L"";
            if (row >= 0) xp_text(L"netcfgx.dll", props_items[row].help, L"", text, ARRAYSIZE(text));
            SetDlgItemTextW(dialog, IDC_ITEM_TEXT, text);
            EnableWindow(GetDlgItem(dialog, IDC_PROPERTIES), row == (int)ARRAYSIZE(props_items) - 1);
            return TRUE;
        }
        if (header->idFrom == IDC_ITEMS && header->code == NM_DBLCLK &&
            ListView_GetNextItem(GetDlgItem(dialog, IDC_ITEMS), -1, LVNI_SELECTED) == (int)ARRAYSIZE(props_items) - 1)
        {
            show_tcpip(GetParent(dialog));
            return TRUE;
        }
        if (header->code == PSN_APPLY)
        {
            int status = 0;
            if (props.changed)
            {
                HCURSOR cursor = SetCursor(LoadCursorW(NULL, IDC_WAIT));
                status = netprops_save();
                SetCursor(cursor);
            }
            if (status)
            {
                WCHAR text[256];
                if (status == 3)
                    netprops_error(dialog, 23005, L"The IP address or subnet mask address is invalid.");
                else
                {
                    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, ERROR_ACCESS_DENIED,
                                   0, text, ARRAYSIZE(text), NULL);
                    netprops_error(dialog, 0, text);
                }
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID_NOCHANGEPAGE);
                return TRUE;
            }
            props.changed = FALSE;
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
        }
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == IDC_PROPERTIES)
        {
            show_tcpip(GetParent(dialog));
            return TRUE;
        }
        return FALSE;
    case WM_DESTROY:
        props_general = NULL;
        return FALSE;
    }
    return FALSE;
}

static int CALLBACK props_sheet_callback(HWND sheet, UINT message, LPARAM lparam)
{
    (void)lparam;
    if (message == PSCB_INITIALIZED) props_sheet = sheet;
    return 0;
}

/* The Properties of the NetworkManager connection UUID, named NAME. */
static void show_connection_properties(HWND owner, const WCHAR *uuid, const WCHAR *name)
{
    HMODULE netshell = xp_module(L"netshell.dll");
    PROPSHEETPAGEW page = {0};
    PROPSHEETHEADERW header = {0};
    WCHAR title[192];
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_INTERNET_CLASSES | ICC_LISTVIEW_CLASSES};
    if (props_sheet)
    {
        SetForegroundWindow(props_sheet);
        return;
    }
    if (!netshell || !xp_module(L"netcfgx.dll")) return;
    InitCommonControlsEx(&controls);
    memset(&props, 0, sizeof(props));
    lstrcpynW(props.uuid, uuid, ARRAYSIZE(props.uuid));
    lstrcpynW(props.name, name, ARRAYSIZE(props.name));
    if (!netprops_load())
    {
        WCHAR text[256], caption[64];
        xp_text(L"netshell.dll", 1401, L"The TCP/IP settings of the connection could not be queried. Cannot "
                L"proceed.", text, ARRAYSIZE(text));
        xp_text(L"netshell.dll", 1060, L"Network Connections", caption, ARRAYSIZE(caption));
        MessageBoxW(owner, text, caption, MB_OK | MB_ICONSTOP);
        return;
    }
    page.dwSize = sizeof(page);
    page.hInstance = netshell;
    page.pszTemplate = MAKEINTRESOURCEW(16004);
    page.pfnDlgProc = props_general_proc;
    xp_text(L"netshell.dll", 1057, L"%1 Properties", title, ARRAYSIZE(title), name);
    header.dwSize = sizeof(header);
    header.dwFlags = PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW | PSH_NOCONTEXTHELP | PSH_USECALLBACK;
    header.hwndParent = owner;
    header.hInstance = netshell;
    header.pszCaption = title;
    header.nPages = 1;
    header.ppsp = &page;
    header.pfnCallback = props_sheet_callback;
    PropertySheetW(&header);
    props_sheet = NULL;
}

/* The Properties of the connection on interface DEVICE (the status sheet's button). */
static void show_device_properties(HWND owner, const WCHAR *device, const WCHAR *name)
{
    WCHAR script[256], quoted[80], uuid[40];
    char out[128] = "";
    shell_quote_w(device, quoted, ARRAYSIZE(quoted));
    swprintf(script, ARRAYSIZE(script), L"nmcli -g GENERAL.CON-UUID device show %ls 2>/dev/null", quoted);
    capture(script, out, sizeof(out));
    for (char *end = out + strlen(out); end > out && (end[-1] == '\n' || end[-1] == ' '); ) *--end = 0;
    MultiByteToWideChar(CP_UTF8, 0, out, -1, uuid, ARRAYSIZE(uuid));
    if (uuid[0]) show_connection_properties(owner, uuid, name);
    else run_settings(CMD_NETWORK_SETTINGS);
}
