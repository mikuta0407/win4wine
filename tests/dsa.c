/* dsa.exe [6]: what DSA_DeleteItem returns and when it gives memory back; with 6, of common controls 6.
 * i686-w64-mingw32-gcc -O1 -o dsa.exe dsa.c -mconsole
 * Runs on Windows too. (The first members of the array are its count, its memory and the room in it.) */
#include <windows.h>
#include <stdio.h>
typedef void *(WINAPI *CREATE)(int,int); typedef int (WINAPI *INSERT)(void*,int,void*);
typedef int (WINAPI *DEL)(void*,int); typedef void *(WINAPI *PTR)(void*,int);
static const char manifest[] = "<?xml version='1.0'?><assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'>"
 "<dependency><dependentAssembly><assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' "
 "processorArchitecture='x86' publicKeyToken='6595b64144ccf1df' language='*'/></dependentAssembly></dependency></assembly>";
int main(int argc,char**argv)
{
    static const int cases[][2]={{6,4},{6,6},{6,7},{2,5},{1,3},{4,9}};
    char path[MAX_PATH]; DWORD n; ULONG_PTR cookie; HMODULE m; int c,i;
    if(argc>1){ ACTCTXA a={sizeof(a)}; HANDLE f,h; GetTempPathA(MAX_PATH,path); lstrcatA(path,"dsa.man");
        f=CreateFileA(path,GENERIC_WRITE,0,0,CREATE_ALWAYS,0,0); WriteFile(f,manifest,sizeof(manifest)-1,&n,0); CloseHandle(f);
        a.lpSource=path; h=CreateActCtxA(&a); if(h==INVALID_HANDLE_VALUE||!ActivateActCtx(h,&cookie)) printf("no context %lu\n",GetLastError()); }
    m=LoadLibraryA("comctl32.dll"); GetModuleFileNameA(m,path,MAX_PATH); printf("%s\n",path);
    CREATE create=(CREATE)GetProcAddress(m,(char*)320); PTR ptr=(PTR)GetProcAddress(m,(char*)323);
    INSERT insert=(INSERT)GetProcAddress(m,(char*)324); DEL del=(DEL)GetProcAddress(m,(char*)326);
    for(c=0;c<6;c++){
        void *d=create(20,cases[c][0]); int *s=d; int item[5];
        printf("grow %d, %d items\n",cases[c][0],cases[c][1]);
        for(i=0;i<cases[c][1];i++){ item[0]=item[1]=item[2]=item[3]=item[4]=0x1000+i; insert(d,0x7fffffff,item); 
            printf("  insert: count %d room %d\n",s[0],s[2]);}
        while(s[0]>0){ int *old=ptr(d,0); int r=del(d,0); int *now=((int**)d)[1];
            printf("  delete 0: ret %d count %d room %d, data %s, old first item %x %x %x\n",r,s[0],s[2],now==old?"same":now?"moved":"null",old[0],old[1],old[2]); }
        printf("  empty: item 0 %s, delete 0 %d, delete -1 %d\n",ptr(d,0)?"set":"null",del(d,0),del(d,-1));
    }
    return 0;
}
