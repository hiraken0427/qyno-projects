/* WIC is only needed while decoding. No object in the image or window
 * retains a COM interface, file handle, or pointer into the managed heap. */
typedef struct { Uint a; Wide b,c; unsigned char d[8]; } GuiGuid;
typedef struct { Word *vtable; } WicObject;
#define WIC(obj,slot,...) API((obj)->vtable[slot],int,WicObject *,__VA_ARGS__)
static void wic_release(WicObject *obj)
{
    if (obj) API(obj->vtable[2],Uint,WicObject *)(obj);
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
    Uint w, h;
    int check = png_check(bytes, size, &w, &h);
    if (check) return check;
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
static int draw_image(GuiRuntime *g, const Word *args, int mask)
{
    GuiImage *image = (GuiImage *)args[IMG_SOURCE];
    GuiDrawing *d = &g->drawing;
    GuiSurface *s = &d->back;
    int64_t x = (int)args[IMG_X], y = (int)args[IMG_Y];
    int sx = 0, sy = 0, sw = image->width, sh = image->height;
    if (mask & (1 << IMG_INDEX)) {
        int index = (int)args[IMG_INDEX], columns = (int)args[IMG_COLUMNS];
        int rows = mask & (1 << IMG_ROWS) ? (int)args[IMG_ROWS] : 1;
        if (columns <= 0 || rows <= 0 || sw % columns || sh % rows)
            return draw_error(g,"image.frame: grid");
        if (index < 0 || index >= (int64_t)columns * rows)
            return draw_error(g,"image.frame: index");
        sw /= columns;
        sh /= rows;
        sx = index % columns * sw;
        sy = index / columns * sh;
    } else if (mask & (1 << IMG_SX)) {
        sx = (int)args[IMG_SX];
        sy = (int)args[IMG_SY];
        sw = (int)args[IMG_SW];
        sh = (int)args[IMG_SH];
        if (sx < 0 || sy < 0 || sw <= 0 || sh <= 0 ||
            (int64_t)sx + sw > (int64_t)image->width || (int64_t)sy + sh > (int64_t)image->height)
            return draw_error(g,"image.region");
    }
    int angle = mask & (1 << IMG_ROTATE) ? (int)args[IMG_ROTATE] % 360 : 0;
    if (angle % 90) return draw_error(g,"rotate");
    if (angle < 0) angle += 360;
    int rw = angle % 180 ? sh : sw, rh = angle % 180 ? sw : sh;
    int w = mask & (1 << IMG_WIDTH) ? (int)args[IMG_WIDTH] : rw;
    int h = mask & (1 << IMG_HEIGHT) ? (int)args[IMG_HEIGHT] : rh;
    if (w < 0 || h < 0) return draw_error(g,"width >= 0, height >= 0");
    if (!w || !h || d->invalid || !d->width || !d->height ||
        x+w <= 0 || y+h <= 0 || x >= s->width || y >= s->height) return 0;
    int right = x+w < s->width ? (int)(x+w) : s->width;
    int bottom = y+h < s->height ? (int)(y+h) : s->height;
    Word flush = LOOKUP(g->gdi,GdiFlush);
    if (!flush || !API(flush,int,void)()) return draw_error(g,"GdiFlush");
    /* Set up the top left pixel and signed steps once, in source space.
     * Mirroring precedes clockwise rotation. No intermediate bitmap. */
    const Uint *origin = image->pixels + sy * image->width + sx;
    int dx = 1, dy = image->width;
    if ((mask & (1 << IMG_FLIP_X)) && args[IMG_FLIP_X]) {
        origin += sw - 1;
        dx = -dx;
    }
    if ((mask & (1 << IMG_FLIP_Y)) && args[IMG_FLIP_Y]) {
        origin += (sh - 1) * dy;
        dy = -dy;
    }
    for (int turn = 0; turn < angle; turn += 90) {
        int height = turn % 180 ? sw : sh;
        origin += (height - 1) * dy;
        int old_dx = dx;
        dx = -dy;
        dy = old_dx;
    }
    for (int j = y<0 ? 0 : (int)y; j<bottom; j++) {
        const Uint *row = origin + ((j-y)*rh/h)*dy;
        Uint *dest = s->pixels + (Word)j*s->width;
        for (int i = x<0 ? 0 : (int)x; i<right; i++) {
            Uint src = row[((i-x)*rw/w)*dx], alpha = src>>24;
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
