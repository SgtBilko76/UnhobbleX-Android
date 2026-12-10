// Reads unhobblex_shortcuts.txt next to the test exe, as the loader does next to itself; no games or desktop keyboard input.
#include <windows.h>
static short held[256];
static SHORT fake_key(int key) {return held[key&255];}
#define GetAsyncKeyState fake_key
#include "../loader/par_shortcuts.h"
#undef GetAsyncKeyState
#define CHECK(v) do {if(!(v)){printf("FAIL line %d\n",__LINE__);return 1;}checks++;}while(0)
int main(int argc,char **argv)
{
    int checks=0;
    (void)argc;(void)argv;
    char path[MAX_PATH];DWORD len=GetModuleFileNameA(NULL,path,MAX_PATH);char *slash=len && len<MAX_PATH-40?strrchr(path,'\\'):NULL;if(!slash)return 2;
    strcpy_s(slash+1,MAX_PATH-(size_t)(slash+1-path),"unhobblex_shortcuts.txt");DeleteFileA(path);
    CHECK(par_shortcut_enabled(PK_PREV));CHECK(!par_shortcut_enabled(PK_TOGGLE));CHECK(!par_shortcut_enabled(PK_RECORD));CHECK(par_shortcut_enabled(PK_RISE));
    held[VK_F5]=(short)0x8000;CHECK(par_shortcut_down(PK_PREV));
    held[VK_CONTROL]=(short)0x8000;CHECK(!par_shortcut_down(PK_PREV));held[VK_CONTROL]=0;
    FILE *f=NULL;fopen_s(&f,path,"w");if(!f)return 3;
    fprintf(f,"UnhobbleX shortcuts 1\nflight 1\n");
    for(int i=0;i<PK_COUNT;i++)fprintf(f,"%d %u\n",i,i==PK_PREV?0x1024bu:i==PK_TOGGLE?0x10350u:i==PK_RECORD?0x10079u:pk_values[i]);
    fclose(f);Sleep(550); // Running loaders pick up edits without a restart.
    CHECK(!par_shortcut_down(PK_PREV));held['K']=(short)0x8000;held[VK_CONTROL]=(short)0x8000;CHECK(par_shortcut_down(PK_PREV));
    held[VK_MENU]=(short)0x8000;CHECK(!par_shortcut_down(PK_PREV));held['P']=(short)0x8000;CHECK(par_shortcut_down(PK_TOGGLE));
    held[VK_SPACE]=(short)0x8000;held[VK_SHIFT]=(short)0x8000;held['W']=(short)0x8000;
    CHECK(par_shortcut_down(PK_RISE));CHECK(par_shortcut_down(PK_FORWARD));CHECK(par_shortcut_down(PK_BOOST));CHECK(par_shortcut_down(PK_CANCEL));
    held[VK_F10]=(short)0x8000;held[VK_MENU]=held[VK_CONTROL]=held[VK_SHIFT]=0;CHECK(par_shortcut_down(PK_RECORD));
    fopen_s(&f,path,"w");fprintf(f,"UnhobbleX shortcuts 1\nflight 0\n0 0\n");fclose(f);pk_loaded=0;
    CHECK(par_shortcut_enabled(PK_RECORD)); // Incomplete writes retain the last valid snapshot.
    fopen_s(&f,path,"w");fclose(f);pk_loaded=0;
    CHECK(par_shortcut_enabled(PK_RECORD)); // Empty/interrupted files must not fault the game.
    fopen_s(&f,path,"w");fprintf(f,"UnhobbleX shortcuts 1\nflight 1\n");
    for(int i=0;i<PK_COUNT;i++)fprintf(f,"%d %u\n",i,i==PK_NEXT?pk_values[PK_PREV]:pk_values[i]);fclose(f);pk_loaded=0;
    CHECK(par_shortcut(PK_NEXT)==0x10075u); // Duplicate active keys reject the whole snapshot.
    fopen_s(&f,path,"w");fprintf(f,"UnhobbleX shortcuts 1\nflight 0\n");for(int i=0;i<PK_COUNT;i++)fprintf(f,"%d %u\n",i,pk_values[i]&~PK_ENABLED);fclose(f);pk_loaded=0;
    CHECK(!par_shortcut_enabled(PK_PREV));CHECK(!par_shortcut_down(PK_RECORD));CHECK(!par_shortcut_down(PK_RISE));
    DeleteFileA(path);
    printf("PASS: %d native shortcut checks\n",checks);return 0;
}
