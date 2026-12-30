/*
 * The services of the computer "Linux" are systemd's, those of the local
 * computer Wine's. Only looks: no service is started, stopped or changed.
 *
 * Copyright 2026 win4wine contributors
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <windows.h>
#include <winsvc.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (ok) return;
    printf("FAIL: %s (error %lu)\n", what, GetLastError());
    failures++;
}

static ENUM_SERVICE_STATUS_PROCESSW *list(SC_HANDLE manager, DWORD state, DWORD *count)
{
    DWORD size = 0, needed;
    void *buffer;

    *count = 0;
    check(!EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, state, NULL, 0, &size, count, NULL, NULL) &&
          GetLastError() == ERROR_MORE_DATA && size, "the size of the list");
    buffer = calloc(1, size);
    check(EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, state, buffer, size, &needed, count, NULL, NULL),
          "the list");
    return buffer;
}

static void look(SC_HANDLE manager, const ENUM_SERVICE_STATUS_PROCESSW *entry)
{
    static const DWORD levels[] = {SERVICE_CONFIG_DESCRIPTION, SERVICE_CONFIG_FAILURE_ACTIONS, 3 /* delayed start */,
                                   4 /* failure actions' flag */, 8 /* triggers */};
    BYTE buffer[8192];
    QUERY_SERVICE_CONFIGW *config = (QUERY_SERVICE_CONFIGW *)buffer;
    SC_HANDLE service = OpenServiceW(manager, entry->lpServiceName, GENERIC_READ);
    SERVICE_STATUS status;
    WCHAR name[256];
    DWORD size, needed, i;

    check(service != NULL, "OpenService");
    if (!service) return;
    check(QueryServiceStatus(service, &status), "QueryServiceStatus");
    check(!QueryServiceConfigW(service, NULL, 0, &needed) && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "the settings' size");
    check(QueryServiceConfigW(service, config, sizeof(buffer), &size) && size == needed, "QueryServiceConfig");
    check(!wcscmp(config->lpDisplayName, entry->lpDisplayName), "the display name");
    check(config->dwStartType >= SERVICE_AUTO_START && config->dwStartType <= SERVICE_DISABLED, "the start type");
    for (i = 0; i < ARRAYSIZE(levels); i++)
    {
        needed = 0;
        check(!QueryServiceConfig2W(service, levels[i], NULL, 0, &needed) && needed, "a level's size");
        check(needed <= sizeof(buffer) && QueryServiceConfig2W(service, levels[i], buffer, needed, &size), "a level");
    }
    size = ARRAYSIZE(name);
    check(GetServiceDisplayNameW(manager, entry->lpServiceName, name, &size) && !wcscmp(name, entry->lpDisplayName) &&
          size == wcslen(name), "GetServiceDisplayName");
    check(!ControlService(service, SERVICE_CONTROL_PAUSE, &status), "a pause");
    check(CloseServiceHandle(service), "CloseServiceHandle");
}

int main(void)
{
    SC_HANDLE local = OpenSCManagerW(NULL, NULL, GENERIC_READ), remote = OpenSCManagerW(L"\\\\linux", NULL, GENERIC_READ);
    ENUM_SERVICE_STATUS_PROCESSW *all, *active, *wine;
    DWORD count, running, wine_count, i, matches = 0;
    SC_HANDLE service;

    if (!remote)
    {
        printf("SKIP: no systemd, or not in a session of win4wine\n");
        return 0;
    }
    all = list(remote, SERVICE_STATE_ALL, &count);
    active = list(remote, SERVICE_ACTIVE, &running);
    wine = list(local, SERVICE_STATE_ALL, &wine_count);
    check(count > 1 && running && running < count, "how many there are");
    for (i = 0; i < count; i++)
    {
        look(remote, &all[i]);
        if (!wcscmp(all[i].lpServiceName, L"systemd-journald")) matches++;
    }
    for (i = 0; i < running; i++)
        check(active[i].ServiceStatusProcess.dwCurrentState != SERVICE_STOPPED, "an active service's state");
    for (i = 0; i < wine_count; i++) if (!wcscmp(wine[i].lpServiceName, L"systemd-journald")) matches += 100;
    check(matches == 1, "whose services are where");
    check(!OpenServiceW(remote, L"no such service", GENERIC_READ) && GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST, "no service");
    check(!CreateServiceW(remote, L"x", L"x", GENERIC_READ, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, 0, L"x",
                          NULL, NULL, NULL, NULL, NULL) && GetLastError() == ERROR_ACCESS_DENIED, "a new service");
    check((service = OpenServiceW(local, L"PlugPlay", GENERIC_READ)) != NULL, "a service of Wine's");
    CloseServiceHandle(service);
    check(CloseServiceHandle(remote), "closing");
    CloseServiceHandle(local);
    printf("%lu services, %lu active; %lu of Wine's; %d failures\n", count, running, wine_count, failures);
    free(all);
    free(active);
    free(wine);
    return failures != 0;
}
