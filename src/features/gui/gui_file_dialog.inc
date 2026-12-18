#define WIC(obj,slot,...) API((obj)->vtable[slot],int,WicObject *,__VA_ARGS__)
#define W(s) ((const Wide *)L##s)
static Uint wide_length(const Wide *s)
{
    Uint n=0;
    while (s[n]) n++;
    return n;
}

/* Native, length-prefixed values. Each result is copied to a managed value
 * before GUI_RELEASE_RESULT. A vector owns its strings. */
static Word *gui_utf8(GuiRuntime *g,const Wide *s,Uint count)
{
    Word fn=LOOKUP(g->kernel,WideCharToMultiByte);
    if (!fn || count>INT32_MAX/3) return NULL;
    Word *value=gui_alloc(g,8+count*3);
    if (!value) return NULL;
    int len=count ? API(fn,int,Uint,Uint,const Wide*,int,void*,int,void*,void*)
        (65001,0x80,s,count,value+1,count*3,NULL,NULL) : 0;
    if (count && !len) { gui_free(g,value); return NULL; }
    *value=len;
    return value;
}
static void free_strings(GuiRuntime *g,Word *list)
{
    if (!list) return;
    for (Word i=1;i<=*list;i++) gui_free(g,(void *)list[i]);
    gui_free(g,list);
}
static int gui_path(GuiRuntime *g,WicObject *item,Word *out,Uint *bytes)
{
    Wide *s=NULL;
    if (WIC(item,5,Uint,Wide**)(item,0x80058000,&s)<0 || !s) return 0;
    Uint n=wide_length(s);
    Word *str=n && n<=32767 ? gui_utf8(g,s,n) : NULL;
    API(LOOKUP(g->ole,CoTaskMemFree),void,void *)(s);
    if (!str) return 0;
    *out=(Word)str;
    *bytes+=*str;
    return *bytes<=16*1024*1024;
}
static int gui_pattern(Wide *s,int filter)
{
    Uint i=0,w=0;
    if (!*s) return !filter;
    for (;;) {
        while (s[i]==' ') i++;
        if (filter) {
            if (s[i]!='*' || s[i+1]!='.') return 0;
            s[w++]='*'; s[w++]='.'; i+=2;
        }
        Uint from=w;
        while (s[i] && s[i]!=';') {
            Wide c=s[i++];
            if (c=='/' || c=='\\' || c=='?' || c==':' || (c=='*' && (!filter || w!=from))) return 0;
            s[w++]=c;
        }
        while (w>from && s[w-1]==' ') w--;
        if (w==from || s[w-1]=='.' || s[from]=='.' || (s[from]=='*' && w!=from+1)) return 0;
        if (!s[i]) { s[w]=0; return 1; }
        if (!filter) return 0;
        i++; s[w++]=';';
    }
}
static int valid_save_name(const Wide *s)
{
    if (!*s) return 1;
    int n=0;
    for (;s[n];n++) {
        Wide c=s[n];
        if (c<32 || c=='/' || c=='\\' || c==':' || c=='*' || c=='?' || c=='"' || c=='<' || c=='>' || c=='|')
            return 0;
    }
    if (s[n-1]==' ' || s[n-1]=='.') return 0;
    /* Windows treats device names as reserved even with a file extension. */
    int end=0;
    while (s[end] && s[end]!='.') end++;
    while (end && s[end-1]==' ') end--;
    if (end!=3 && end!=4) return 1;
    Uint key=(s[0]|32)*65536u+(s[1]|32)*256u+(s[2]|32);
#define DEVICE(a,b,c) ((a)*65536u+(b)*256u+(c))
    if (end==3) return key!=DEVICE('c','o','n') && key!=DEVICE('p','r','n') &&
        key!=DEVICE('a','u','x') && key!=DEVICE('n','u','l');
    if (key!=DEVICE('c','o','m') && key!=DEVICE('l','p','t')) return 1;
#undef DEVICE
    return !(s[3]>='1' && s[3]<='9') && s[3]!=185 && s[3]!=178 && s[3]!=179;
}
static int file_dialog(GuiRuntime *g,const GuiRequest *q)
{
    static const GuiGuid cls[]={
        {0xdc1c5a9c,0xe88a,0x4dde,{0xa5,0xa1,0x60,0xf8,0x2a,0x20,0xae,0xf7}},
        {0xc0b4e2f3,0xba21,0x4773,{0x8d,0xba,0x33,0x5e,0xc9,0x46,0xeb,0x8b}}};
    static const GuiGuid iid[]={
        {0xd57c7288,0xd4ad,0x4768,{0xbe,0x02,0x9d,0x96,0x95,0x32,0xd9,0x60}},
        {0x84bccd23,0x5fde,0x4cdb,{0xae,0xa4,0xaf,0x64,0xb8,0x3d,0x78,0xab}}};
    static const GuiGuid shell_item={0x43826d1e,0xe718,0x42ee,{0xbc,0x55,0xa1,0xe2,0x61,0xc3,0x7b,0xfe}};
    int save=q->id==BI_GUI_SAVE_FILE,folder=q->id==BI_GUI_OPEN_FOLDER,multi=q->id==BI_GUI_OPEN_FILES;
    Wide *s[5]={0};
    WicObject *dialog=NULL,*set=NULL,*item=NULL,*start=NULL;
    int status=ERROR_WINDOW_OPERATION,initialized=0;
    Word *list=NULL;
    Uint bytes=0,n=1;
    for (int i=0;i<5-folder;i++)
        if ((q->mask>>i&1) && !(s[i+folder]=gui_wide(g,q->args[i]))) goto cleanup;
    if ((s[0] && !gui_pattern(s[0],1)) || (s[4] && !gui_pattern(s[4],0))) goto cleanup;
    if (s[3] && !valid_save_name(s[3])) goto cleanup;
    if (!g->ole) g->ole=load(g,W("ole32.dll"));
    if (!g->ole || API(LOOKUP(g->ole,CoInitializeEx),int,void*,Uint)(NULL,2)<0) goto cleanup;
    initialized=1;
    if (API(LOOKUP(g->ole,CoCreateInstance),int,const GuiGuid*,void*,Uint,const GuiGuid*,WicObject**)
        (&cls[save],NULL,1,&iid[save],&dialog)<0) goto cleanup;
    Uint flags=0x848 | (save?2:0x1000) | (folder?32:0) | (multi?512:0);
    if (WIC(dialog,9,Uint)(dialog,flags)<0) goto cleanup;
    if (!folder) {
        const Wide *pattern=s[0]?s[0]:W("*.*");
        const Wide *spec[]={pattern,pattern};
        if (WIC(dialog,4,Uint,const Wide **)(dialog,1,spec)<0) goto cleanup;
    }
    if (s[1] && *s[1] && WIC(dialog,17,Wide*)(dialog,s[1])<0) goto cleanup;
    if (s[2] && *s[2]) {
        if (!g->shell) g->shell=load(g,W("shell32.dll"));
        Word fn=g->shell?LOOKUP(g->shell,SHCreateItemFromParsingName):0;
        Wide *path=gui_alloc(g,65536);
        Uint size=path?API(LOOKUP(g->kernel,GetFullPathNameW),Uint,Wide*,Uint,Wide*,void*)(s[2],32768,path,NULL):0;
        int ok=fn && size && size<32768 &&
            API(fn,int,Wide*,void*,const GuiGuid*,WicObject**)(path,NULL,&shell_item,&start)>=0;
        gui_free(g,path);
        Uint attrs=0;
        if (!ok || WIC(start,6,Uint,Uint*)(start,0x20000000,&attrs)<0 || !(attrs&0x20000000) ||
            WIC(dialog,12,WicObject*)(dialog,start)<0) goto cleanup;
    }
    if (s[3] && *s[3] && WIC(dialog,15,Wide*)(dialog,s[3])<0) goto cleanup;
    if (s[4] && *s[4] && WIC(dialog,22,Wide*)(dialog,s[4])<0) goto cleanup;
    g->modal++;
    int hr=WIC(dialog,3,Word)(dialog,g->hwnd);
    g->modal--;
    if ((Uint)hr==0x800704c7) { status=0; goto cleanup; }
    if (hr<0) goto cleanup;
    if (multi && (WIC(dialog,27,WicObject**)(dialog,&set)<0 ||
        WIC(set,7,Uint*)(set,&n)<0 || !n || n>4096)) goto cleanup;
    list=gui_alloc(g,(n+1)*8);
    if (!list) goto cleanup;
    *list=n;
    for (Uint i=0;i<n;i++) {
        if ((multi?WIC(set,8,Uint,WicObject**)(set,i,&item):WIC(dialog,20,WicObject**)(dialog,&item))<0 ||
            !gui_path(g,item,&list[i+1],&bytes)) goto cleanup;
        wic_release(item); item=NULL;
    }
    g->result=multi?(Word)list:list[1];
    g->strings=list; list=NULL;
    status=0;
cleanup:
    free_strings(g,list);
    wic_release(item); wic_release(set); wic_release(start); wic_release(dialog);
    if (initialized) API(LOOKUP(g->ole,CoUninitialize),void,void)();
    for (int i=0;i<5;i++) gui_free(g,s[i]);
    return status?failure(g,status,"IFileDialog"):0;
}
