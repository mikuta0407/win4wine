/* Smoke test for the import used by Direct3D 9 applications. */
#include <stdio.h>
#include <windows.h>
#include <d3dx9.h>

int main(void)
{
    D3DXMATRIX matrix;
    if (D3DXMatrixTranslation(&matrix, 1.0f, 2.0f, 3.0f) != &matrix ||
        matrix._41 != 1.0f || matrix._42 != 2.0f || matrix._43 != 3.0f)
    {
        fputs("D3DXMatrixTranslation returned an unexpected result\n", stderr);
        return 1;
    }
    puts("PASS: D3DX9_43 static import and matrix translation");
    return 0;
}
