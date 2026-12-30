#include "store_art.h"
#include "pkg_cache.h"
#include "miniz.h"
#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#include "stb_image.h"
#ifdef _WIN32
#include <crtdbg.h>
#endif

static const char *root, *id = "0123456789abcdef01234567";
static pkg_detail_t pkg;
static int parses, reads, icons, offline, missing;
static uint8_t *sample;
static size_t bytes;
const char *pkg_cache_get_dir(void) { return root; }
int pkg_parser_parse(const char *path, pkg_detail_t *out) {
    assert(!strcmp(path,pkg.path));
    parses++;
    if (offline) return -1;
    *out = pkg;
    out->pictures_checked = 1;
    if (!missing) {
        out->picture_offset[0] = 128;
        out->picture_offset[1] = 256;
        out->picture_size[0] = out->picture_size[1] = (uint32_t)bytes;
    }
    return 0;
}
ssize_t smb_client_pread(const char *path, void *buf, size_t len, uint64_t off) {
    assert(!strcmp(path,pkg.path) && len==bytes);
    assert(off==(!strncmp(pkg.title_id,"PPSA",4)?128:256));
    reads++;
    if (offline) return -1;
    memcpy(buf,sample,len);
    return (ssize_t)len;
}
int pkg_cache_get_icon_for_detail(const pkg_detail_t *p, uint8_t **buf, size_t *len) {
    (void)p;
    icons++;
    *buf=malloc(bytes);
    memcpy(*buf,sample,bytes); *len=bytes;
    return 0;
}
int pkg_parser_get_icon(const char *path,uint64_t offset,uint32_t n,uint8_t **out,size_t *len) {
    abort();
}
static void expect(const char *format,int w,int h) {
    uint8_t *png=NULL; size_t len=0;
    assert(!store_original_art(&pkg,id,format,&png,&len));
    int width,height,channels;
    uint8_t *decoded=stbi_load_from_memory(png,(int)len,&width,&height,&channels,3);
    assert(decoded && width==w && height==h);
    if (!strcmp(format,"stage")) assert(decoded[0]<decoded[3*(w-1)]);
    if (missing && !strcmp(format,"poster")) {
        assert(decoded[0]==218 && decoded[3*(w*h-1)]==218);
    }
    stbi_image_free(decoded); free(png);
}
static void check_r19_migration(void) {
    /* Seed only the previous build's source and an obsolete square PNG. */
    char dir[1024], file[1152];
    pkg.mtime=99;
    mz_ulong tag=mz_crc32(0,(const unsigned char *)"test",4);
    snprintf(dir,sizeof(dir),"%s/art1-%s-63-%llx-%08x",root,id,
             (unsigned long long)pkg.file_size,(unsigned)tag);
    assert(!mkdir(dir,0755));
    snprintf(file,sizeof(file),"%s/stage.png",dir);
    FILE *f=fopen(file,"wb"); assert(f);
    assert(fwrite(sample,1,bytes,f)==bytes); fclose(f);
    uint8_t *rgb=malloc(3840*2160*3); assert(rgb);
    for (int y=0;y<2160;y++) for (int x=0;x<3840;x++) {
        uint8_t *pixel=rgb+3*(y*3840+x);
        pixel[0]=210; pixel[1]=(uint8_t)(y/10); pixel[2]=20;
    }
    size_t length;
    uint8_t *png=tdefl_write_image_to_png_file_in_memory(rgb,3840,2160,3,&length);
    free(rgb); assert(png);
    snprintf(file,sizeof(file),"%s/background.png",dir);
    f=fopen(file,"wb"); assert(f);
    assert(fwrite(png,1,length,f)==length); fclose(f);
    offline=1;
    assert(store_art_quality(&pkg,id)==3);
    expect("stage",960,324);
    expect("stage",960,324);
    expect("tile",370,209);
    assert(parses==4 && reads==2 && icons==3);
    f=fopen(file,"rb"); assert(f);
    uint8_t *check=malloc(length); assert(check);
    assert(fread(check,1,length,f)==length && !memcmp(check,png,length));
    free(check); free(png); fclose(f);
    puts("R19 migration: stale PNG skipped, 4K source preserved, no NAS or icon fallback");
}
static void *stage(void *arg) { (void)arg; expect("stage",960,324); return NULL; }
int main(int argc,char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    assert(argc==2 || argc==3);
    root=argv[1];
    const char *names[]={"ps5.png","ps4.png","both.png"};
    for (int i=0;i<3;i++) {
        size_t len=0;
        const uint8_t *data=store_platform_badge(names[i],&len);
        assert(data && len && data==store_platform_badge(names[i],&len));
        int w,h;
        uint8_t *pixels=stbi_load_from_memory(data,(int)len,&w,&h,NULL,4);
        assert(pixels && w==(i==2 ? 200 : 100) && h==44 && !pixels[3]);
        stbi_image_free(pixels);
        char file[1024]; snprintf(file,sizeof(file),"%s/%s",root,names[i]);
        FILE *fp=fopen(file,"wb"); assert(fp); fwrite(data,1,len,fp); fclose(fp);
    }
    assert(!store_platform_badge("unknown.png",&bytes));
    size_t off_len=0, hold_len=0;
    const uint8_t *off=store_picker_art("meter-off.png",&off_len);
    assert(off && off==store_picker_art("meter-hold.png",&hold_len) && off_len==hold_len);
    for(int i=-1;i<=100;i++) {
        char name[24]; size_t len=0;
        if(i<0) strcpy(name,"meter-off.png"); else snprintf(name,sizeof(name),"meter-%d.png",i);
        const uint8_t *data=store_picker_art(name,&len);
        assert(data && len && data==store_picker_art(name,&len));
        int w,h;
        uint8_t *px=stbi_load_from_memory(data,(int)len,&w,&h,NULL,4);
        assert(px && w==490 && h==14 && !px[3]);
        int fill=0;
        for (int x=0;x<w;x++) {
            uint8_t *p=px+4*(7*w+x);
            if (i<0) assert(!p[3]); else assert(p[3]==255);
            if (p[0]==0x92) fill++;
        }
        assert(fill==(i<0?0:(i*490+50)/100));
        stbi_image_free(px);
    }
    const char *variants[]={"normal","focus","selected","muted","empty"};
    for(int i=0;i<5;i++) {
        size_t len=0; char name[40]; int w,h;
        snprintf(name,sizeof(name),"row-0-%s.png",variants[i]);
        const uint8_t *row=store_picker_art(name,&len);
        name[4]='7';
        assert(row && row==store_picker_art(name,&len));
        uint8_t *px=stbi_load_from_memory(row,(int)len,&w,&h,NULL,4);
        assert(px && w==984 && h==76 && !px[3] && !!px[4*(38*w+40)+3]==(i!=4));
        stbi_image_free(px);
    }
    assert(!store_picker_art("meter-101.png",&bytes) && !store_picker_art("meter--1.png",&bytes));
    assert(!store_picker_art("row-8-normal.png",&bytes) && !store_picker_art("meter-01.png",&bytes));
    puts("All 101 meter levels, hidden state and five row styles passed");
    strcpy(pkg.path,"smb://local/test.pkg"); strcpy(pkg.title_id,"PPSA00001");
    strcpy(pkg.content_id,"test"); pkg.file_size=100000; pkg.mtime=1;
    uint8_t pixels[32*32*3]; memset(pixels,218,sizeof(pixels));
    sample=tdefl_write_image_to_png_file_in_memory(pixels,32,32,3,&bytes);
    if (argc==3) {
        offline=1;
        expect("stage",960,324); expect("tile",370,209);
        assert(!parses && !reads && !icons);
        puts("Cache reopened by a new process without reading the NAS or cover");
        free(sample); return 0;
    }
    pthread_t a,b;
    assert(!pthread_create(&a,NULL,stage,NULL));
    assert(!pthread_create(&b,NULL,stage,NULL));
    pthread_join(a,NULL); pthread_join(b,NULL);
    assert(parses==1 && reads==1 && icons==0);
    offline=1;
    expect("stage",960,324); expect("tile",370,209); expect("billboard",960,209);
    expect("poster",370,555); expect("campaign",960,329); expect("pair",960,289); expect("duo",512,384);
    assert(parses==1 && reads==1 && icons==0);
    pkg.mtime++;
    expect("tile",370,209);
    assert(parses==2 && reads==1 && icons==1);
    offline=0;
    strcpy(pkg.title_id,"CUSA00001");
    expect("tile",370,209);
    assert(parses==3 && reads==2 && icons==1);
    pkg.file_size++; missing=1;
    expect("tile",370,209); expect("tile",370,209); expect("poster",370,555);
    assert(parses==4 && reads==2 && icons==3);
    assert(store_art_quality(&pkg,id)==1);
    uint8_t *buf=NULL; size_t n=0;
    assert(store_original_art(&pkg,id,"../icon",&buf,&n)!=0);
    check_r19_migration();
    pkg.mtime++;
    expect("square",384,384); expect("square",384,384);
    assert(icons==4 && parses==4 && reads==2);
    free(sample);
    puts("Original art: single concurrent extraction, seven offline formats, revision invalidation, PS4/PS5, retry and cached fallback passed");
    return 0;
}
