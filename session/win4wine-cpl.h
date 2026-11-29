#define IDD_WINDOWS 101
#define IDD_LOGON 102
#define IDD_BOOT 103
#define IDC_SNAP 1001
#define IDC_LOGON_LABEL 1002
#define IDC_RUNS 1003
#define IDC_TEXT 1004
#define IDC_BOLD 1005
#define IDC_ITALIC 1006
#define IDC_ADD 1007
#define IDC_REMOVE 1008
#define IDC_RESET 1009
#define IDC_BOOT_LABEL 1010
#define IDC_STYLE 1011
#define IDC_NOTE 1012

#define IDI_W4W_SETTINGS 201
#define IDI_W4W_NETWORK 203
#define IDS_SETTINGS 211
#define IDS_SYSTEM 212
#define IDS_NETWORK 213
#define IDS_SETTINGS_INFO 221
#define IDS_SYSTEM_INFO 222
#define IDS_NETWORK_INFO 223

#ifndef RC_INVOKED
void win4wine_properties(HWND owner, HINSTANCE instance);
HICON win4wine_icon(void);
#endif
