#include "store_art.h"
#include "scan_platform.h"
#include "pkg_cache.h"
#include "miniz.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#include "stb_image.h"

#define MAX_PNG (10 * 1024 * 1024)
typedef struct { const char *name; int w, h, banner; } format_t;
static const format_t formats[] = {
    {"square",384,384,0}, {"stage",960,324,1}, {"billboard",960,209,1}, {"campaign",960,329,1},
    {"pair",960,289,1}, {"tile",370,209,0}, {"poster",370,555,0}, {"duo",512,384,0}
};

/* Bound concurrent decodes and coalesce simultaneous thumb/hero requests. */
static pthread_mutex_t locks[] = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER };

static int png(const uint8_t *p, size_t n) {
    return p && n >= 45 && n < MAX_PNG && !memcmp(p,"\x89PNG\r\n\x1a\n",8) &&
           !memcmp(p+n-8,"IEND\xae\x42\x60\x82",8);
}

static uint8_t *read_png(const char *path, size_t *size) {
    FILE *f = fopen(path,"rb");
    if (!f) return NULL;
    long len = fseek(f,0,SEEK_END) ? -1 : ftell(f);
    rewind(f);
    uint8_t *p = len > 0 && len < MAX_PNG ? malloc(len) : NULL;
    if (p && (fread(p,1,len,f) != (size_t)len || !png(p,len))) {
        free(p); p = NULL;
    }
    fclose(f);
    if (p) *size = len;
    return p;
}

static void save(const char *path, const void *bytes, size_t size) {
    char tmp[1200];
    snprintf(tmp,sizeof(tmp),"%s.tmp",path);
    FILE *f = fopen(tmp,"wb");
    if (!f) return;
    int complete = fwrite(bytes,1,size,f) == size;
    if (fclose(f) || !complete || rename(tmp,path)) unlink(tmp);
}

/* Never let a failed SMB range request silently substitute icon0 as pic0. */
static uint8_t *read_picture(const pkg_detail_t *pkg, int index, size_t *size) {
    uint64_t off = pkg->picture_offset[index];
    uint32_t len = pkg->picture_size[index];
    if (!off || !len || len >= MAX_PNG || off >= pkg->file_size || len > pkg->file_size-off) return NULL;
    uint8_t *data = NULL;
    if (!strncmp(pkg->path,"smb://",6)) {
        data = malloc(len);
        if (!data || smb_client_pread(pkg->path,data,len,off) != (ssize_t)len) {
            free(data); return NULL;
        }
        *size = len;
    } else if (pkg_parser_get_icon(pkg->path,off,len,&data,size)) return NULL;
    return data;
}

static uint8_t *background(const pkg_detail_t *pkg, const char *dir, size_t *len, int *retry) {
    char path[1152], absent[1152];
    snprintf(path,sizeof(path),"%s/background.png",dir);
    snprintf(absent,sizeof(absent),"%s/no-background-v2",dir);
    uint8_t *image = read_png(path,len);
    if (image || access(absent,F_OK) == 0) return image;
    pkg_detail_t fresh;
    if (!pkg->pictures_checked) {
        if (pkg_parser_parse(pkg->path,&fresh) || !fresh.pictures_checked ||
            fresh.file_size != pkg->file_size || strcmp(fresh.content_id,pkg->content_id)) {
            *retry = 1; return NULL;
        }
        pkg = &fresh;
    }
    int index = !strcmp(scan_platform(pkg->title_id,pkg->content_id,pkg->path),"PS5") ? 0 : 1;
    if (!pkg->picture_size[index]) {
        save(absent,"1",1);
        return NULL;
    }
    image = read_picture(pkg,index,len);
    if (!image || !png(image,*len)) {
        free(image); *retry = 1; return NULL;
    }
    save(path,image,*len);
    return image;
}

/* Non-interlaced 8-bit RGB/RGBA package backgrounds exceed the icon
 * decoder's 2048px cap. Stream them into an RGB preview with a box filter,
 * keeping only two scanlines, one band of sums and the output in memory.
 * Other (small) PNG formats still go through the existing icon decoder. */
static uint32_t art_be32(const uint8_t *p) {
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}

typedef struct {
    unsigned w,h,step,channels,stride,used,y,out_w;
    uint8_t *row,*prev,*rgb;
    uint32_t *sums;
} art_rows_t;

static int paeth(int a,int b,int c) {
    int da=abs(b-c), db=abs(a-c), dc=abs(a+b-2*c);
    return da<=db && da<=dc ? a : db<=dc ? b : c;
}

static int art_rows(const void *buf,int count,void *opaque) {
    art_rows_t *r=opaque;
    const uint8_t *in=buf;
    while (count>0) {
        if (r->y>=r->h) return 0;
        unsigned n=r->stride-r->used;
        if (n>(unsigned)count) n=count;
        memcpy(r->row+r->used,in,n);
        in+=n; count-=n; r->used+=n;
        if (r->used<r->stride) continue;
        unsigned filter=r->row[0], ch=r->channels;
        if (filter>4) return 0;
        for (unsigned i=1; i<r->stride; ++i) {
            int a=i>ch ? r->row[i-ch] : 0, b=r->prev[i], c=i>ch ? r->prev[i-ch] : 0;
            r->row[i] += filter==4 ? paeth(a,b,c) : filter==3 ? (a+b)/2 :
                         filter==2 ? b : filter==1 ? a : 0;
        }
        for (unsigned x=0; x<r->w; ++x) {
            unsigned off=(x/r->step)*3;
            for (unsigned k=0; k<3; ++k) r->sums[off+k]+=r->row[1+x*ch+k];
        }
        if ((r->y+1)%r->step==0 || r->y+1==r->h) {
            uint8_t *dst=r->rgb+(r->y/r->step)*r->out_w*3;
            for (unsigned i=0; i<r->out_w; ++i) {
                unsigned cols=r->w-i*r->step;
                unsigned divisor=(cols<r->step ? cols : r->step)*(r->y%r->step+1);
                for (unsigned k=i*3;k<i*3+3;k++) {
                    dst[k]=(r->sums[k]+divisor/2)/divisor;
                    r->sums[k]=0;
                }
            }
        }
        uint8_t *swap=r->prev; r->prev=r->row; r->row=swap;
        r->used=0; r->y++;
    }
    return 1;
}

static uint8_t *decode_art(uint8_t *src,size_t bytes,int *width,int *height) {
    if (!png(src,bytes) || art_be32(src+8)!=13 || memcmp(src+12,"IHDR",4)) return NULL;
    unsigned w=art_be32(src+16),h=art_be32(src+20);
    if (!w || !h || w>4096 || h>4096 || w*h>4096u*2304u) return NULL;
    if (w<=2048 && h<=2048)
        return stbi_load_from_memory(src,(int)bytes,width,height,NULL,3);
    if (src[24]!=8 || (src[25]!=2 && src[25]!=6) || src[26] || src[27] || src[28]) return NULL;
    art_rows_t r={0};
    r.w=w; r.h=h; r.channels=src[25]==2 ? 3 : 4;
    r.stride=1+w*r.channels;
    r.step=(w>h?w:h)/960;
    r.out_w=(w+r.step-1)/r.step;
    unsigned out_h=(h+r.step-1)/r.step;
    /* The original has already been saved. Coalesce IDAT payloads in this
     * private read buffer, never modifying the on-disk source. */
    size_t compressed=0;
    for (size_t off=33; off<=bytes-12;) {
        size_t n=art_be32(src+off);
        if (n>bytes-off-12) return NULL;
        if (!memcmp(src+off+4,"IDAT",4)) {
            if (mz_crc32(0,src+off+4,n+4)!=art_be32(src+off+8+n)) return NULL;
            memmove(src+compressed,src+off+8,n);
            compressed+=n;
        }
        off+=n+12;
    }
    if (!compressed) return NULL;
    r.row=malloc(r.stride);
    r.prev=calloc(1,r.stride);
    r.sums=calloc(r.out_w*3,sizeof(*r.sums));
    r.rgb=malloc(r.out_w*out_h*3);
    int ok=r.row && r.prev && r.sums && r.rgb &&
        tinfl_decompress_mem_to_callback(src,&compressed,art_rows,&r,TINFL_FLAG_PARSE_ZLIB_HEADER) &&
        r.y==h && !r.used;
    free(r.row); free(r.prev); free(r.sums);
    if (!ok) { free(r.rgb); return NULL; }
    *width=(int)r.out_w; *height=(int)out_h;
    return r.rgb;
}

/* Reduce the whole image to a small color field, then smooth and expand it.
 * No identifiable cover, logo or hard edge should remain in a fallback banner. */
enum { FIELD_W=12, FIELD_H=7 };
typedef uint8_t field_t[FIELD_H][FIELD_W][3];
static void color_field(field_t field,const uint8_t *src,int w,int h) {
    for (int j=0;j<FIELD_H;j++) for (int i=0;i<FIELD_W;i++) {
        unsigned sum[3]={0}, count=0;
        int x0=i*w/FIELD_W, y0=j*h/FIELD_H;
        for (int y=y0;y<=(j+1)*h/FIELD_H-1;y+=2)
            for (int x=x0;x<=(i+1)*w/FIELD_W-1;x+=2) {
                for (int k=0;k<3;k++) sum[k]+=src[(y*w+x)*3+k];
                count++;
            }
        for (int k=0;k<3;k++) field[j][i][k]=count ? sum[k]/count : src[(y0*w+x0)*3+k];
    }
    for (int pass=0;pass<3;pass++) {
        field_t old;
        memcpy(old,field,sizeof(old));
        for (int y=0;y<FIELD_H;y++) for (int x=0;x<FIELD_W;x++)
            for (int k=0;k<3;k++)
                field[y][x][k]=(4*old[y][x][k]+old[y?y-1:y][x][k]+
                    old[y+1<FIELD_H?y+1:y][x][k]+old[y][x?x-1:x][k]+
                    old[y][x+1<FIELD_W?x+1:x][k]+4)/8;
    }
}

static int mix256(int a,int b,int t) { return (a*(256-t)+b*t+128)/256; }

static uint8_t *render(const format_t *fmt,uint8_t *src,size_t bytes,int cover,size_t *length) {
    int sw,sh;
    uint8_t *image=decode_art(src,bytes,&sw,&sh);
    if (!image) return NULL;
    int w=fmt->w,h=fmt->h;
    uint8_t *rgb=malloc(w*h*3);
    if (!rgb) { stbi_image_free(image); return NULL; }
    int stage=!strcmp(fmt->name,"stage"), pair=!strcmp(fmt->name,"pair");
    /* Match the center crop of background-backed posters. */
    int soft=fmt->banner || (cover && strcmp(fmt->name,"poster"));
    field_t field;
    if (soft) color_field(field,image,sw,sh);
    /* Fit the real scene to the right of the text column. Leave the
     * bottom of the stage dark for the row of selectable thumbnails. */
    int limit_h=stage ? 256 : h;
    int limit_w=fmt->banner ? w*59/100 : w;
    int fw=limit_w, fh=limit_h;
    if (sw*limit_h>sh*limit_w) fh=sh*limit_w/sw; else fw=sw*limit_h/sh;
    int left=fmt->banner ? w-fw-(w*3/5-fw)/4 : (w-fw)/2;
    int top=(limit_h-fh)/2;
    int cropW=sw*h>sh*w ? sh*w/h : sw;
    int cropH=sw*h>sh*w ? sh : sw*h/w;
    int fade=fw/6+1;
    for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
        uint8_t *pixel=rgb+(y*w+x)*3;
        if (!soft) {
            int sx=(sw-cropW)/2+x*cropW/w, sy=(sh-cropH)/2+y*cropH/h;
            memcpy(pixel,image+(sy*sw+sx)*3,3);
            continue;
        }
        int u=x*(FIELD_W-1)*256/w,v=y*(FIELD_H-1)*256/h;
        int a=u>>8,b=v>>8;
        int brightness=pair ? 94 : 85+90*x/w;
        for (int k=0;k<3;k++) {
            int upper=mix256(field[b][a][k],field[b][a+1][k],u&255);
            int lower=mix256(field[b+1][a][k],field[b+1][a+1][k],u&255);
            pixel[k]=mix256(upper,lower,v&255)*brightness/256;
        }
        /* A cover is useful on a card. It should never appear as a
         * sharp square floating over a wide banner. */
        if (pair || (cover && fmt->banner)) continue;
        int dx=x-left,dy=y-top;
        if (dx<0 || dy<0 || dx>=fw || dy>=fh) continue;
        int opacity=256;
        if (fmt->banner) {
            int edge=dx<fw-1-dx ? dx : fw-1-dx;
            if (edge<fade) opacity=edge*256/fade;
            if (stage || top) {
                int bottom=fh-1-dy;
                if (bottom<44) opacity=opacity*bottom/44;
                if (top && dy<44) opacity=opacity*dy/44;
            }
        }
        int fx=dx*(sw-1)*256/fw, fy=dy*(sh-1)*256/fh;
        int offset=((fy>>8)*sw+(fx>>8))*3;
        int right=sw>1 ? 3 : 0, below=sh>1 ? sw*3 : 0;
        for (int k=0;k<3;k++) {
            const uint8_t *p=image+offset+k;
            int upper=mix256(p[0],p[right],fx&255);
            int lower=mix256(p[below],p[below+right],fx&255);
            pixel[k]=mix256(pixel[k],mix256(upper,lower,fy&255),opacity);
        }
    }
    stbi_image_free(image);
    uint8_t *out=tdefl_write_image_to_png_file_in_memory_ex(rgb,w,h,3,length,1,0);
    free(rgb);
    return out;
}
static int art_directory(const pkg_detail_t *pkg, const char *id, char *dir, size_t capacity) {
    if (!pkg || !pkg->file_size || !id || strlen(id)!=24 || strspn(id,"0123456789abcdef")!=24) return -1;
    /* The ID identifies a catalog path. Bind cached images to the same file
     * revision used by incremental scans, plus the package identity. */
    mz_ulong tag = mz_crc32(0,(const unsigned char *)pkg->content_id,strlen(pkg->content_id));
    tag = mz_crc32(tag,(const unsigned char *)pkg->app_version,strlen(pkg->app_version));
    int n = snprintf(dir,capacity,"%s/art1-%s-%llx-%llx-%08x",pkg_cache_get_dir(),id,
                     (unsigned long long)pkg->mtime,(unsigned long long)pkg->file_size,(unsigned)tag);
    if (n<0 || (size_t)n>=capacity) return -1;
    return 0;
}

int store_art_quality(const pkg_detail_t *pkg, const char *id) {
    char dir[1024], path[1152];
    if (art_directory(pkg,id,dir,sizeof(dir))) return 2;
    struct stat st;
    snprintf(path,sizeof(path),"%s/background.png",dir);
    if (!stat(path,&st) && st.st_size>=45 && st.st_size<MAX_PNG) return 3;
    snprintf(path,sizeof(path),"%s/no-background-v2",dir);
    if (!access(path,F_OK)) return 1;
    int index = !strcmp(scan_platform(pkg->title_id,pkg->content_id,pkg->path),"PS5") ? 0 : 1;
    return !pkg->pictures_checked ? 2 : pkg->picture_size[index] ? 3 : 1;
}

int store_original_art(const pkg_detail_t *pkg, const char *id, const char *variant,
                       uint8_t **data, size_t *size) {
    const format_t *fmt = NULL;
    if (!variant) return -1;
    for (size_t i=0; i<sizeof(formats)/sizeof(formats[0]); ++i)
        if (!strcmp(variant,formats[i].name)) fmt = formats+i;
    if (!fmt) return -1;
    char dir[1024], path[1152];
    if (art_directory(pkg,id,dir,sizeof(dir))) return -1;
    /* Keep art1 source files (including R19's 4K copies). Only derived
     * PNGs change version, so a cold R20 render requires no NAS connection. */
    snprintf(path,sizeof(path),!strcmp(fmt->name,"poster") ? "%s/r22-%s.png" : "%s/r20-%s.png",dir,fmt->name);
    pthread_mutex_t *lock = &locks[id[0]&1];
    pthread_mutex_lock(lock);
    *data = read_png(path,size);
    if (!*data) {
        mkdir(dir,0755);
        size_t len = 0;
        int retry = 0;
        /* Landing covers never need a background lookup or a full 4K decode. */
        int square = !strcmp(fmt->name,"square");
        uint8_t *image = square ? NULL : background(pkg,dir,&len,&retry);
        if (image) {
            *data = render(fmt,image,len,0,size);
            free(image);
            if (!*data) retry=1;
        }
        if (!*data) {
            uint8_t *icon = NULL;
            if (pkg_cache_get_icon_for_detail(pkg,&icon,&len)) {
                if (pkg->has_icon && pkg->icon_offset && pkg->icon_size && pkg->icon_size < MAX_PNG)
                    pkg_parser_get_icon(pkg->path,pkg->icon_offset,pkg->icon_size,&icon,&len);
            }
            if (icon) {
                *data = render(fmt,icon,len,!square,size);
                free(icon);
            }
        }
        /* A transient read failure must not permanently replace a backdrop. */
        if (*data && !retry) save(path,*data,*size);
    }
    pthread_mutex_unlock(lock);
    return *data ? 0 : -1;
}

/* Small transparent badges shared by the preview and console. Glyph strokes
 * use a 100x44 design grid so the single and joined tags scale identically. */
static int badge_segment(int x,int y,int x0,int y0,int x1,int y1) {
    int dx=x1-x0,dy=y1-y0, len=dx*dx+dy*dy;
    int dot=(x-x0)*dx+(y-y0)*dy;
    if (dot<0 || dot>len) return 0;
    int cross=(x-x0)*dy-(y-y0)*dx;
    return cross*cross<=len*2;
}

static int badge_stroke(int x,int y,int ps5) {
    static const int paths[][4]={
        {14,14,30,14},{30,14,33,16},{33,16,33,21},{33,21,30,23},
        {30,23,17,23},{17,23,14,25},{14,25,14,32},
        {59,14,48,14},{48,14,45,17},{45,17,43,27},{43,27,40,30},{40,30,34,30},
        {84,14,65,14},{65,14,65,22},{65,22,80,22},{80,22,83,24},
        {83,24,83,28},{83,28,80,30},{80,30,64,30},
        {80,13,63,25},{63,25,86,25},{80,12,80,32}
    };
    if (x<10 || x>88 || y<10 || y>34) return 0;
    for (size_t i=0;i<sizeof(paths)/sizeof(paths[0]);++i) {
        if (i>=12 && ((i<19)!=ps5)) continue;
        const int *s=paths[i];
        if (badge_segment(x,y,s[0],s[1],s[2],s[3])) return 1;
    }
    return 0;
}

const uint8_t *store_platform_badge(const char *name,size_t *length) {
    static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
    static uint8_t *data[3];
    static size_t sizes[3];
    int idx=!strcmp(name,"ps5.png") ? 0 : !strcmp(name,"ps4.png") ? 1 :
            !strcmp(name,"both.png") ? 2 : -1;
    if (idx<0) return NULL;
    pthread_mutex_lock(&mutex);
    if (!data[idx]) {
        int w=idx==2 ? 200 : 100, h=44;
        uint8_t *rgba=calloc(w*h,4);
        if (rgba) {
            for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
                int dx=x<w/2 ? x : w-1-x, dy=y<h/2 ? y : h-1-y;
                int r=dx<6 && dy<6 ? (6-dx)*(6-dx)+(6-dy)*(6-dy) : 0;
                if (r>40) continue;
                int ps5=idx==0 || (idx==2 && x<106-y/3);
                int ink=badge_stroke(x-(idx==2 && !ps5 ? 100 : 0),y,ps5);
                int value=dx<1 || dy<1 || r>26 ? 115 : ps5!=ink ? 246 : 10;
                uint8_t *p=rgba+(y*w+x)*4;
                p[0]=p[1]=p[2]=value; p[3]=250;
            }
            data[idx]=tdefl_write_image_to_png_file_in_memory_ex(rgba,w,h,4,&sizes[idx],6,0);
            free(rgba);
        }
    }
    *length=sizes[idx];
    const uint8_t *result=data[idx];
    pthread_mutex_unlock(&mutex);
    return result;
}

// Fixed-size, shared installer surfaces. Each percentage is encoded once.
// Row slots have distinct URLs so a recycled row can update independently,
// but share the same cached bytes for each appearance.
const uint8_t *store_picker_art(const char *name, size_t *length) {
    enum { OFF=101, NORMAL, SELECTED, FOCUS, MUTED, EMPTY, COUNT };
    static const char *styles[]={"normal.png","selected.png","focus.png","muted.png","empty.png"};
    static uint8_t *cache[COUNT];
    static size_t sizes[COUNT];
    static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
    int index=-1;
    *length=0;
    if (!strcmp(name,"meter-off.png") || !strcmp(name,"meter-hold.png")) index=OFF;
    else if (!strncmp(name,"meter-",6)) {
        const char *num=name+6;
        size_t digits=strspn(num,"0123456789");
        if (!digits || digits>3 || (digits>1 && *num=='0') || strcmp(num+digits,".png")) return NULL;
        index=atoi(num);
        if (index>100) return NULL;
    } else if (!strncmp(name,"row-",4) && name[4]>='0' && name[4]<='7' && name[5]=='-') {
        for (int i=NORMAL;i<COUNT;i++) if (!strcmp(name+6,styles[i-NORMAL])) index=i;
    }
    if (index<0) return NULL;
    pthread_mutex_lock(&mutex);
    if (!cache[index]) {
        const int row=index>=NORMAL, w=row?984:490, h=row?76:14, radius=row?13:6;
        uint8_t *pixels=calloc((size_t)w*h,4);
        if (pixels) {
            for (int y=0;y<h && index!=OFF && index!=EMPTY;y++) for (int x=0;x<w;x++) {
                int dx=x<w/2?x:w-1-x, dy=y<h/2?y:h-1-y;
                int a=dx<radius?radius-dx:0, b=dy<radius?radius-dy:0;
                if (a*a+b*b>radius*radius) continue;
                unsigned color;
                if (!row) color=x<(index*w+50)/100 ? 0x92dcff : 0x404958;
                else if (index==FOCUS) color=dx<3 || dy<3 || a*a+b*b>100 ? 0xe1f5ff : 0x374e69;
                else if (index==SELECTED) color=x<9 ? 0x91daff : 0x233d59;
                else color=index==MUTED ? 0x141923 : 0x202935;
                uint8_t *p=pixels+(y*w+x)*4;
                p[0]=(uint8_t)(color>>16); p[1]=(uint8_t)(color>>8); p[2]=(uint8_t)color; p[3]=255;
            }
            cache[index]=tdefl_write_image_to_png_file_in_memory_ex(pixels,w,h,4,&sizes[index],3,0);
            free(pixels);
        }
    }
    const uint8_t *result=cache[index];
    *length=sizes[index];
    pthread_mutex_unlock(&mutex);
    return result;
}
