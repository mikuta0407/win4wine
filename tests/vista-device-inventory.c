#include <stdio.h>
#include <windows.h>
#include <setupapi.h>

int main(void)
{
    HDEVINFO devices = SetupDiGetClassDevsW(NULL, L"ROOT", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA device = {.cbSize = sizeof(device)};
    DWORD index, error, found = 0;
    WCHAR id[256], name[256], description[256];

    if (devices == INVALID_HANDLE_VALUE)
    {
        fprintf(stderr, "SetupDiGetClassDevsW failed: %lu.\n", GetLastError());
        return 1;
    }

    for (index = 0; SetupDiEnumDeviceInfo(devices, index, &device); ++index)
    {
        if (!SetupDiGetDeviceInstanceIdW(devices, &device, id, ARRAYSIZE(id), NULL) ||
                wcsncmp(id, L"ROOT\\W4W_", 9))
            continue;
        if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_FRIENDLYNAME, NULL,
                (BYTE *)name, sizeof(name), NULL) || !name[0])
        {
            fprintf(stderr, "Inventory entry %ls has no readable name.\n", id);
            SetupDiDestroyDeviceInfoList(devices);
            return 1;
        }
        if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_DEVICEDESC, NULL,
                (BYTE *)description, sizeof(description), NULL) || wcscmp(name, description))
        {
            fprintf(stderr, "Inventory entry %ls has a mismatched device description.\n", id);
            SetupDiDestroyDeviceInfoList(devices);
            return 1;
        }
        ++found;
    }

    error = GetLastError();
    SetupDiDestroyDeviceInfoList(devices);
    if (error != ERROR_NO_MORE_ITEMS)
    {
        fprintf(stderr, "SetupDiEnumDeviceInfo failed: %lu.\n", error);
        return 1;
    }
    printf("SetupAPI enumerated %lu present inventory entries with friendly names.\n", found);
    return found ? 0 : 1;
}
