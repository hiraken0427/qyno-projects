/* WIC is only needed while decoding. No object in the image or window
 * retains a COM interface, file handle, or pointer into the managed heap. */
typedef struct { Uint a; Wide b,c; unsigned char d[8]; } GuiGuid;
typedef struct { Word *vtable; } WicObject;
#define WIC(obj,slot,...) API((obj)->vtable[slot],int,WicObject *,__VA_ARGS__)
static void wic_release(WicObject *obj)
{
    if (obj) API(obj->vtable[2],Uint,WicObject *)(obj);
}

static Uint png_uint(const unsigned char *p)
{
    return (Uint)p[0]<<24 | (Uint)p[1]<<16 | (Uint)p[2]<<8 | p[3];
}

/* Some WIC decoders accept a stream truncated after the last scanline.
 * Check chunk boundaries and the mandatory end marker before decoding. */
static int complete_png(const unsigned char *bytes, Uint size)
{
    for (Uint offset = 8; size - offset >= 12;) {
        Uint length = png_uint(bytes + offset);
        if (length > size - offset - 12) return 0;
        if (png_uint(bytes + offset + 4) == 0x49454e44) /* IEND */
            return length == 0 && png_uint(bytes + offset + 8) == 0xae426082;
        offset += length + 12;
    }
    return 0;
}

static void release_image(GuiRuntime *g, GuiImage *image)
{
    if (!image) return;
    g->image_bytes -= image->width * image->height * 4;
    API(g->release_pages,int,void *,Word,Uint)(image,0,0x8000);
}

static int load_image(GuiRuntime *g, const unsigned char *bytes, Uint size)
{
    static const Wide ole[] = {'o','l','e','3','2','.','d','l','l',0};
    static const GuiGuid factory_id = {0xcacaf262,0x9370,0x4615,{0xa1,0x3b,0x9f,0x55,0x39,0xda,0x4c,0x0a}};
    static const GuiGuid factory_iid = {0xec5ec8a9,0xc395,0x4314,{0x9c,0x77,0x54,0xd7,0xa9,0x35,0xff,0x70}};
    static const GuiGuid png = {0x1b7cfaf4,0x713f,0x473c,{0xbb,0xcd,0x61,0x37,0x42,0x5f,0xae,0xaf}};
    static const GuiGuid pbgra = {0x6fddc324,0x4e03,0x4bfe,{0xb1,0x85,0x3d,0x77,0x76,0x8d,0xc9,0x10}};
    g->loaded_image = 0;
    if (size < 33 || png_uint(bytes) != 0x89504e47 || png_uint(bytes+4) != 0x0d0a1a0a ||
        png_uint(bytes+8) != 13 || png_uint(bytes+12) != 0x49484452) return GUI_BAD_PNG;
    Uint w = png_uint(bytes+16), h = png_uint(bytes+20);
    if (!w || !h) return GUI_BAD_PNG;
    if (w > 16384 || h > 16384 || (Word)w*h > 16777216) return GUI_IMAGE_LIMIT;
    if (!complete_png(bytes,size)) return GUI_BAD_PNG;
    Uint length = w*h*4;
    if (g->image_bytes + length > 268435456) return GUI_IMAGE_LIMIT;
    if (!g->ole) g->ole = load(g,ole);
    if (!g->ole) return failure(g,ERROR_RUNTIME_DLL_LOAD,"ole32.dll");
    Word init = LOOKUP(g->ole,CoInitializeEx), uninit = LOOKUP(g->ole,CoUninitialize);
    Word create = LOOKUP(g->ole,CoCreateInstance);
    if (!init || !uninit || !create) return failure(g,ERROR_RUNTIME_DLL_SYMBOL,"ole32.dll");
    int status = API(init,int,void *,Uint)(NULL,2);
    /* RPC_E_CHANGED_MODE: the calling thread already owns a different apartment. */
    if (status < 0 && (Uint)status != 0x80010106) return failure(g,ERROR_WINDOW_OPERATION,"CoInitializeEx");
    WicObject *factory=NULL, *stream=NULL, *decoder=NULL, *frame=NULL, *converter=NULL;
    int error = GUI_BAD_PNG;
    Uint width=0,height=0;
    if (API(create,int,const GuiGuid *,void *,Uint,const GuiGuid *,WicObject **)
            (&factory_id,NULL,1,&factory_iid,&factory) < 0 ||
        WIC(factory,14,WicObject **)(factory,&stream) < 0 || /* CreateStream */
        WIC(factory,7,const GuiGuid *,void *,WicObject **)(factory,&png,NULL,&decoder) < 0 ||
        WIC(factory,10,WicObject **)(factory,&converter) < 0) {
        error = failure(g,ERROR_WINDOW_OPERATION,"WIC factory");
        goto done;
    }
    /* The alpha threshold passed to Initialize is a double in the sixth
     * argument slot. The freestanding GUI blob uses integer registers only,
     * so pass the identical eight zero bytes for 0.0 in its Win64 stack slot. */
    if (WIC(stream,16,const unsigned char *,Uint)(stream,bytes,size) < 0 || /* InitializeFromMemory */
        WIC(decoder,4,WicObject *,Uint)(decoder,stream,0) < 0 ||
        WIC(decoder,13,Uint,WicObject **)(decoder,0,&frame) < 0 ||
        WIC(frame,3,Uint *,Uint *)(frame,&width,&height) < 0 ||
        width != w || height != h ||
        WIC(converter,8,WicObject *,const GuiGuid *,Uint,void *,Word,Uint)
            (converter,frame,&pbgra,0,NULL,0,0) < 0) goto done;
    GuiImage *image = API(g->allocate_pages,GuiImage *,Word,Word,Uint,Uint)
        (0,sizeof(*image)+length,0x3000,4);
    if (!image) {
        error = failure(g,ERROR_WINDOW_OPERATION,"VirtualAlloc");
        goto done;
    }
    image->width=w;
    image->height=h;
    g->image_bytes += length;
    if (WIC(converter,7,void *,Uint,Uint,Uint *)(converter,NULL,w*4,length,image->pixels) < 0) {
        release_image(g,image);
        goto done;
    }
    g->loaded_image = (Word)image;
    error = 0;
done:
    wic_release(converter);
    wic_release(frame);
    wic_release(decoder);
    wic_release(stream);
    wic_release(factory);
    if (status >= 0) API(uninit,void,void)();
    return error;
}
#undef WIC

/* The destination DIB is opaque BGRX. WIC has already multiplied the
 * source channels by alpha. Only the visible rectangle is visited. */
static int draw_image(GuiRuntime *g, const Word *args, int nargs)
{
    GuiImage *image = (GuiImage *)args[2];
    GuiDrawing *d = &g->drawing;
    GuiSurface *s = &d->back;
    int64_t x=(int)args[0], y=(int)args[1];
    int w = nargs == 3 ? (int)image->width : (int)args[3];
    int h = nargs == 3 ? (int)image->height : (int)args[4];
    if (w < 0 || h < 0) return draw_error(g,"width >= 0, height >= 0");
    if (!w || !h || d->invalid || !d->width || !d->height ||
        x+w <= 0 || y+h <= 0 || x >= s->width || y >= s->height) return 0;
    int right = x+w < s->width ? (int)(x+w) : s->width;
    int bottom = y+h < s->height ? (int)(y+h) : s->height;
    Word flush = LOOKUP(g->gdi,GdiFlush);
    if (!flush || !API(flush,int,void)()) return draw_error(g,"GdiFlush");
    for (int j = y<0 ? 0 : (int)y; j<bottom; j++) {
        const Uint *row = image->pixels + (j-y)*image->height/h*image->width;
        Uint *dest = s->pixels + (Word)j*s->width;
        for (int i = x<0 ? 0 : (int)x; i<right; i++) {
            Uint src = row[(i-x)*image->width/w], alpha = src>>24;
            if (!alpha) continue;
            Uint pixel = src & 0xffffff;
            if (alpha < 255) {
                Uint bg = dest[i];
                for (int shift=0; shift<24; shift+=8)
                    pixel += ((((bg>>shift)&255)*(255-alpha)+127)/255) << shift;
            }
            dest[i] = pixel;
        }
    }
    return 0;
}
