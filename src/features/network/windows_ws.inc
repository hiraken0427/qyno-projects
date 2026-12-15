/* Secure WebSockets on Windows retain the WinHTTP session for the full
   lifetime of the upgraded handle. Certificate checks stay enabled. */
static void win_ws_drop(SocketState *s,NetRequest *q){
 void *lib=s->winlib;
 int(__attribute__((ms_abi))*close)(void*)=(__typeof__(close))q->symbol(lib,"WinHttpCloseHandle");
 unsigned(__attribute__((ms_abi))*shutdown)(void*,unsigned short,void*,unsigned)=(__typeof__(shutdown))q->symbol(lib,"WinHttpWebSocketShutdown");
 if(close){
   if(s->web){if(shutdown)shutdown(s->web,1000,0,0);close(s->web);}
   if(s->conn)close(s->conn);
   if(s->session)close(s->session);
 }
 q->unload(lib);s->winlib=s->web=s->session=s->conn=0;
}
static void win_ws(Session *x,Url *u,Transfer *t,Bytes *b){
 NetRequest *q=x->q;SocketState *s=x->s;
 if(u)s->winlib=q->load((const uint16_t*)u"winhttp.dll",0,2048);
 void *lib=s->winlib;
 q->status=UNAVAILABLE;
 if(!lib)return;
 s->live=1;
#define WINAPI(ret,name,...) ret(__attribute__((ms_abi))*name)(__VA_ARGS__)=(__typeof__(name))q->symbol(lib,#name); if(!name)goto failed
 WINAPI(void*,WinHttpOpen,const uint16_t*,int,void*,void*,int);
 WINAPI(void*,WinHttpConnect,void*,void*,int,int);
 WINAPI(void*,WinHttpOpenRequest,void*,const uint16_t*,void*,void*,void*,void*,int);
 WINAPI(int,WinHttpSetOption,void*,int,void*,int);
 WINAPI(int,WinHttpSetTimeouts,void*,int,int,int,int);
 WINAPI(int,WinHttpCloseHandle,void*);
 WINAPI(int,WinHttpSendRequest,void*,void*,int,void*,int,int,Word);
 WINAPI(int,WinHttpReceiveResponse,void*,void*);
 WINAPI(int,WinHttpQueryHeaders,void*,unsigned,void*,void*,unsigned*,void*);
 WINAPI(int,WinHttpAddRequestHeaders,void*,void*,int,int);
 WINAPI(void*,WinHttpWebSocketCompleteUpgrade,void*,Word);
 WINAPI(unsigned,WinHttpWebSocketSend,void*,int,void*,unsigned);
 WINAPI(unsigned,WinHttpWebSocketReceive,void*,void*,unsigned,unsigned*,int*);
 WINAPI(unsigned,WinHttpWebSocketQueryCloseStatus,void*,unsigned short*,void*,unsigned,unsigned*);
#undef WINAPI
 unsigned ms=time_left(x);if(!ms)goto failed;
 if(u){
    q->status=TLS_FAILURE;
    s->session=WinHttpOpen((const uint16_t*)u"QYNO",1,0,0,0);
    if(!s->session)goto failed;
    unsigned proto=0x2800;
    if(!WinHttpSetOption(s->session,84,&proto,4)){proto=0x800;if(!WinHttpSetOption(s->session,84,&proto,4))goto failed;}
    s->conn=WinHttpConnect(s->session,wide_ascii(q,u->host),u->port,0);
    if(!s->conn)goto failed;
    void *req=WinHttpOpenRequest(s->conn,(const uint16_t*)u"GET",wide_ascii(q,u->text+u->path),0,0,0,0x800040);
    if(!req)goto failed;
    unsigned status=0,len=4,policy=0;
    int ok=WinHttpSetTimeouts(req,ms,ms,ms,ms)&&WinHttpSetOption(req,88,&policy,4)&&WinHttpSetOption(req,114,0,0);
    for(int i=0;ok&&i<t->count-1;i++)ok=WinHttpAddRequestHeaders(req,wide_ascii(q,t->headers[i]),-1,0x20000000);
    if(ok&&WinHttpSendRequest(req,0,0,0,0,0,0)&&WinHttpReceiveResponse(req,0)){
       q->status=PROTOCOL;
       if(WinHttpQueryHeaders(req,0x20000013,0,&status,&len,0)&&status==101)s->web=WinHttpWebSocketCompleteUpgrade(req,0);
    }
    WinHttpCloseHandle(req);
    if(!s->web)goto failed;
    q->status=0;s->ws=1;q->result=(Word)s;return;
 }
 q->status=0;
 if(b){
    WinHttpSetOption(s->web,5,&ms,4);
    q->os=WinHttpWebSocketSend(s->web,q->arg[7]?0:2,b->s,b->n);
    if(q->os)q->status=q->os==12002?TIMEOUT:LOST;else q->result=b->n;
    return;
 }
 U8 *data=alloc(q,s->limit+1);unsigned total=0;
 for(;;){
    unsigned n=0;int kind;
    ms=time_left(x);if(!ms)return;
    WinHttpSetOption(s->web,6,&ms,4);
    q->os=WinHttpWebSocketReceive(s->web,data+total,s->limit+1-total,&n,&kind);
    if(q->os){q->status=q->os==12002?TIMEOUT:LOST;return;}
    if(kind==4){
      unsigned short code=0;U8 reason[124];
      if(WinHttpWebSocketQueryCloseStatus(s->web,&code,reason,sizeof(reason),&n)){q->status=PROTOCOL;return;}
      s->code=code==1005?0:code;s->reason=bytes(q,reason,n);
      if(s->code&&s->code!=1000&&s->code!=1001)q->status=LOST;
      q->result=option(q,0,0);socket_drop(x);return;
    }
    total+=n;if(total>s->limit){q->status=TOO_BIG;return;}
    if(kind==0||kind==2){ws_result(x,kind==2?1:2,data,total);return;}
 }
failed:
 socket_drop(x);
}
