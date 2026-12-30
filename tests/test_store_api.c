#include "store_api.h"
#include "store_art.h"
#include "scan_platform.h"
#include "store_state.h"
#include "store_queue_bridge.h"
#include "store_projection.h"
#include "pkg_scanner.h"
#include "install_queue.h"
#include "assets_store_defaults.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <crtdbg.h>
#endif

static pkg_detail_t packages[1000];
static size_t package_count = 3;
static json_t *jobs;
static int enqueue_calls, installed_mask;
int store_art_quality(const pkg_detail_t *pkg,const char *id) {
    (void)id;
    return pkg->pictures_checked ? (int)pkg->picture_size[0] : 2;
}
size_t pkg_scanner_get_count(void) { return package_count; }
int pkg_scanner_get_at(size_t n, pkg_detail_t *out) { if (n >= package_count) return -1; *out = packages[n]; return 0; }
int pkg_scanner_find_by_path(const char *path, pkg_detail_t *out) {
    for (size_t n = 0; n < package_count; n++) if (!strcmp(path, packages[n].path)) { *out = packages[n]; return 0; }
    return -1;
}
void pkg_scanner_check_install_eligibility(const pkg_detail_t *pkg, pkg_install_eligibility_t *out) {
    memset(out, 0, sizeof(*out)); out->can_install = pkg->pkg_type == PKG_TYPE_BASE;
    out->is_installed = !!(installed_mask & 1);
    out->package_installed = !!(installed_mask & (1 << (pkg->pkg_type-1)));
    out->can_install = !out->package_installed && (out->is_installed || pkg->pkg_type == PKG_TYPE_BASE);
    out->disabled_reason = out->package_installed ? "Installed" : out->can_install ? "" : "Base package is not installed";
}
char *pkg_scanner_drives_to_json(void) { return strdup("[{\"id\":\"nas\",\"path\":\"smb://server/PS5\",\"type\":\"smb\",\"mounted\":true}]"); }
char *pkg_scanner_packages_for_drive_to_json_ex(const char *drive, const char *language) { (void)drive; (void)language; return strdup("[]"); }
int pkg_scanner_start_scan(void) { return 1; }
void pkg_scanner_get_status(pkg_scan_status_t *out) { memset(out, 0, sizeof(*out)); }
char *install_queue_to_json(void) {
    json_t *object = json_pack("{s:O}", "jobs", jobs);
    char *result = json_dumps(object, JSON_COMPACT); json_decref(object); return result;
}
int install_queue_add_store_group(const install_queue_request_t *requests, size_t count, uint64_t *ids) {
    enqueue_calls++;
    for (size_t n = 0; n < count; n++) {
        size_t i; json_t *job; ids[n] = 0;
        json_array_foreach(jobs, i, job) {
            const char *path = json_string_value(json_object_get(job, "path"));
            const char *state = json_string_value(json_object_get(job, "state"));
            if (!strcmp(path, requests[n].path) && strcmp(state, "failed")) ids[n] = (uint64_t)json_integer_value(json_object_get(job, "id"));
        }
        if (ids[n]) continue;
        ids[n] = json_array_size(jobs) + 1;
        job = json_pack("{s:I,s:s,s:s,s:s,s:s,s:I,s:I,s:b,s:i}", "id", (json_int_t)ids[n],
            "path", requests[n].path, "state", "queued", "error", "", "title_name", requests[n].title_name,
            "total_bytes", (json_int_t)requests[n].total_bytes, "downloaded_bytes", (json_int_t)0,
            "native_accepted", 0, "native_result", 0);
        json_object_set_new(job, "title_id", json_string(requests[n].title_id));
        json_object_set_new(job, "kind", json_string(requests[n].kind));
        json_array_append_new(jobs, job);
    }
    return 0;
}
int install_queue_add_store(const install_queue_request_t *request, uint64_t *id) { return install_queue_add_store_group(request, 1, id); }
int install_queue_cancel(uint64_t id) { (void)id; return 0; }
size_t install_queue_clear_ids(const uint64_t *ids, size_t count) { (void)ids; return count; }
static json_t *call(const char *method, const char *path, const char *token, json_t *body, int loopback, int expected) {
    char auth[80] = "", *request = body ? json_dumps(body, JSON_COMPACT) : NULL, *response = NULL;
    if (token) snprintf(auth, sizeof(auth), "Bearer %s", token);
    int status = store_api_request(method, path, auth, request ? request : "", loopback, &response);
    free(request);
    if (status != expected) fprintf(stderr, "%s %s: expected %d got %d\n", method, path, expected, status);
    assert(status == expected && response);
    json_t *out = json_loads(response, JSON_REJECT_DUPLICATES, NULL); free(response); assert(out); return out;
}
static void read_secret(const char *directory, const char *name, char out[65]) {
    char path[700]; snprintf(path, sizeof(path), "%s/%s", directory, name);
    FILE *file = fopen(path, "rb"); assert(file); assert(fread(out, 1, 64, file) == 64); out[64] = 0; fclose(file);
}
static void check_selection(const char *directory, const char *native, json_t *projection) {
    char key[65]; read_secret(directory, "selection-key", key);
    const char *url = "/api/store/selection";
    json_t *map = json_object_get(projection,"packageSelections");
    const char *group = json_string_value(json_object_get(json_array_get(map,0),"gameId"));
    const char *ids[3];
    for (int n=0; n<3; n++) ids[n]=json_string_value(json_object_get(json_array_get(map,n),"storeProductId"));
    json_t *input=json_pack("{s:s}","group",group);
    json_decref(call("POST",url,key,input,0,403));
    json_decref(call("POST",url,native,input,1,403));
    json_decref(call("GET","/api/store/projection",key,NULL,1,403));
    for (installed_mask=0; installed_mask<8; ++installed_mask) {
        json_t *reply=call("POST",url,key,input,1,200);
        for (int n=0;n<3;n++)
            assert(!strcmp(json_string_value(json_object_get(json_object_get(reply,"items"),ids[n])),
                (installed_mask & (1 << n)) ? "installed" : "available"));
        json_decref(reply);
    }
    installed_mask=1;
    json_object_set_new(input,"selected",json_pack("[s]",ids[0]));
    json_decref(call("POST",url,key,input,1,409));
    json_object_set_new(input,"selected",json_pack("[s]","outside-group"));
    json_decref(call("POST",url,key,input,1,400));
    json_object_set_new(input,"selected",json_pack("[ss]",ids[1],ids[1]));
    json_decref(call("POST",url,key,input,1,400));
    assert(!enqueue_calls);
    json_object_set_new(input,"selected",json_pack("[ss]",ids[2],ids[1]));
    json_t *reply=call("POST",url,key,input,1,202);
    assert(json_integer_value(json_object_get(reply,"queued"))==2 && json_object_size(reply)==1);
    json_decref(reply);
    assert(json_array_size(jobs)==2 && !strcmp(json_string_value(json_object_get(json_array_get(jobs,0),"kind")),"update"));
    json_decref(call("POST",url,key,input,1,409));
    assert(enqueue_calls==1);
    json_array_clear(jobs); installed_mask=0;
    json_object_set_new(input,"selected",json_pack("[sss]",ids[2],ids[1],ids[0]));
    json_decref(call("POST",url,key,input,1,202));
    assert(json_array_size(jobs)==3 && !strcmp(json_string_value(json_object_get(json_array_get(jobs,0),"kind")),"base"));
    json_t *watch=json_pack("{s:s,s:b}","group",group,"progress",1);
    json_decref(call("POST",url,key,watch,0,403));
    json_decref(call("POST",url,native,watch,1,403));
    json_object_set_new(watch,"selected",json_pack("[s]",ids[0]));
    json_decref(call("POST",url,key,watch,1,400));
    json_object_del(watch,"selected");
    json_t *active=json_array_get(jobs,0);
    json_object_set_new(active,"state",json_string("installing"));
    json_object_set_new(active,"total_bytes",json_integer(9000000000LL));
    json_object_set_new(active,"downloaded_bytes",json_integer(4500000000LL));
    json_t *unrelated=json_deep_copy(active);
    json_object_set_new(unrelated,"id",json_integer(9));
    json_object_set_new(unrelated,"path",json_string("smb://server/Other/0.pkg"));
    json_array_append_new(jobs,unrelated);
    reply=call("POST",url,key,watch,1,200);
    json_t *progress=json_object_get(reply,"progress");
    assert(json_object_size(progress)==3);
    json_t *base=json_object_get(progress,ids[0]);
    assert(!strcmp(json_string_value(json_object_get(base,"phase")),"installing"));
    assert(json_integer_value(json_object_get(base,"bytes"))==4500000000LL);
    assert(json_integer_value(json_object_get(base,"total"))==9000000000LL);
    assert(json_object_size(base)==5 && !json_object_get(base,"path") && !json_object_get(base,"error"));
    json_decref(reply);
    json_t *retry=json_deep_copy(active);
    json_object_set_new(retry,"id",json_integer(10));
    json_object_set_new(retry,"state",json_string("submitted"));
    json_object_set_new(retry,"is_direct_storage",json_true());
    json_array_insert_new(jobs,0,retry);
    reply=call("POST",url,key,watch,1,200);
    base=json_object_get(json_object_get(reply,"progress"),ids[0]);
    assert(json_is_true(json_object_get(base,"direct")) && !strcmp(json_string_value(json_object_get(base,"phase")),"submitted"));
    assert(enqueue_calls==2);
    json_decref(reply); json_decref(watch);
    json_array_clear(jobs); enqueue_calls=0; json_decref(input);
    puts("Package picker: installed masks, local authorization, validation and atomic submissions passed");
}
static void check_v2(const char *token, const char *native) {
    json_decref(call("GET","/api/admin/native-store/layout-v2/draft",NULL,NULL,0,401));
    json_t *r=call("GET","/api/admin/native-store/layout-v2/draft",token,NULL,0,200);
    json_t *layout=json_deep_copy(json_object_get(r,"layout"));
    assert(json_array_size(json_object_get(layout,"tabs"))==5);
    const char *first_id=json_string_value(json_object_get(json_array_get(json_object_get(r,"products"),0),"id"));
    char product_id[37];snprintf(product_id,sizeof(product_id),"%s",first_id);
    json_decref(r);
    /* Custom tabs, mixed placement and columns exercise the flexible renderer,
     * not the fixed-slot conversion used by the old PC admin. */
    json_t *tabs=json_object_get(layout,"tabs"), *tab=json_array_get(tabs,0);
    json_t *row=json_deep_copy(json_array_get(json_object_get(tab,"sections"),0));
    json_object_set_new(row,"id",json_string("featured-grid"));
    json_object_set_new(row,"type",json_string("grid"));
    json_object_set_new(row,"pool",json_string("all"));
    json_object_set_new(row,"layout",json_pack("{s:s,s:s,s:i}","width","half","height","tall","columns",3));
    json_object_set_new(row,"pinnedProductIds",json_pack("[s]",product_id));
    json_object_set_new(tab,"id",json_string("my-games"));
    json_object_set_new(tab,"sections",json_pack("[O]",row));
    while(json_array_size(tabs)>1)json_array_remove(tabs,1);
    for(int n=1;n<7;n++) {
        json_t *t=json_deep_copy(tab);char id[32];snprintf(id,sizeof(id),"custom-%d",n);
        json_object_set_new(t,"id",json_string(id));json_array_append_new(tabs,t);
    }
    json_decref(row);
    json_t *body=json_pack("{s:i,s:O}","revision",0,"layout",layout);
    json_decref(call("PUT","/api/admin/native-store/layout-v2/draft",token,body,0,200));
    json_decref(call("PUT","/api/admin/native-store/layout-v2/draft",token,body,0,409));json_decref(body);
    r=call("GET","/api/store/projection",native,NULL,1,200);
    assert(!json_object_get(json_object_get(r,"storeSafe"),"nativeStoreLayoutV2"));json_decref(r);
    body=json_pack("{s:O}","layout",layout);
    r=call("POST","/api/admin/native-store/layout-v2/draft/preview",token,body,0,200);
    assert(json_is_true(json_object_get(r,"v2TransportSupported")) && json_array_size(json_object_get(r,"tabs"))==7);
    json_decref(r);json_decref(body);
    body=json_pack("{s:i,s:i}","draftRevision",0,"activeRevision",0);
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/publish",token,body,0,409));
    json_object_set_new(body,"draftRevision",json_integer(1));
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/publish",NULL,body,0,401));
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/publish",token,body,0,200));
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/publish",token,body,0,409));json_decref(body);
    r=call("GET","/api/store/projection",native,NULL,1,200);
    json_t *safe=json_object_get(r,"storeSafe"),*published=json_object_get(safe,"nativeStoreLayoutV2");
    assert(published && !json_object_get(safe,"nativeStoreLayout") && json_array_size(json_object_get(published,"tabs"))==7);
    const char *output=getenv("STORE_V2_PROJECTION");if(output)assert(!json_dump_file(r,output,JSON_COMPACT));json_decref(r);
    /* Invalid inputs may neither overwrite the draft nor the active layout. */
    tab=json_array_get(tabs,0);json_object_set_new(tab,"visible",json_string("true"));
    body=json_pack("{s:i,s:O}","revision",1,"layout",layout);
    json_decref(call("PUT","/api/admin/native-store/layout-v2/draft",token,body,0,400));
    json_object_set_new(tab,"visible",json_true());json_object_set_new(tab,"id",json_string("custom-1"));
    json_decref(call("PUT","/api/admin/native-store/layout-v2/draft",token,body,0,400));
    json_object_set_new(tab,"id",json_string("my-games"));
    row=json_array_get(json_object_get(tab,"sections"),0);
    json_object_set_new(row,"featuredProductId",json_string("KF0000-KFCB00000_00-FFFFFFFFFFFFFFFF"));
    json_decref(call("PUT","/api/admin/native-store/layout-v2/draft",token,body,0,400));
    json_object_set_new(row,"featuredProductId",json_string(""));
    json_object_set_new(tab,"label",json_string("Changed tab"));
    json_decref(call("PUT","/api/admin/native-store/layout-v2/draft",token,body,0,200));json_decref(body);
    body=json_pack("{s:i,s:i}","draftRevision",2,"activeRevision",1);
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/publish",token,body,0,200));json_decref(body);
    body=json_pack("{s:i,s:i}","activeRevision",2,"sourceRevision",1);
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/rollback",token,body,0,200));
    json_decref(call("POST","/api/admin/native-store/layout-v2/active/rollback",token,body,0,409));json_decref(body);
    r=call("GET","/api/admin/native-store/layout-v2/active/history",token,NULL,0,200);
    assert(json_integer_value(json_object_get(r,"currentRevision"))==3 && json_array_size(json_object_get(r,"items"))==3);json_decref(r);
    /* A moved/removed pinned package is dropped from the projection, not the saved draft. */
    pkg_detail_t backup=packages[0];snprintf(packages[0].path,sizeof(packages[0].path),"smb://server/PS5/moved.pkg");
    r=call("GET","/api/store/projection",native,NULL,1,200);
    safe=json_object_get(r,"storeSafe");assert(json_object_get(safe,"nativeStoreLayoutV2"));json_decref(r);
    r=call("GET","/api/admin/native-store/layout-v2/active",token,NULL,0,200);
    assert(json_array_size(json_object_get(r,"missingProductIds"))==1);json_decref(r);packages[0]=backup;
    json_decref(layout);
    puts("V2 draft/publication/conflicts/history/rollback/catalog reconciliation passed");
}

static void check_password_modes(const char *password,const char *directory) {
    char token[65], previous[65], native[65];
    json_t *input=json_pack("{s:s}","password",password);
    json_t *reply=call("POST","/api/admin/login",NULL,input,0,200);
    snprintf(token,sizeof(token),"%s",json_string_value(json_object_get(reply,"token")));
    snprintf(previous,sizeof(previous),"%s",token);json_decref(reply);json_decref(input);
    input=json_pack("{s:b,s:s}","enabled",1,"password","next");
    json_decref(call("POST","/api/admin/password",NULL,input,0,401));
    reply=call("POST","/api/admin/password",token,input,0,200);
    snprintf(token,sizeof(token),"%s",json_string_value(json_object_get(reply,"token")));json_decref(reply);json_decref(input);
    json_decref(call("GET","/api/admin/catalog",previous,NULL,0,401));
    json_decref(call("GET","/api/admin/catalog",token,NULL,0,200));
    input=json_pack("{s:s}","password",password);
    json_decref(call("POST","/api/admin/login",NULL,input,0,401));json_decref(input);
    input=json_pack("{s:b}","enabled",0);
    json_decref(call("POST","/api/admin/password",NULL,input,0,401));
    reply=call("POST","/api/admin/password",token,input,0,200);
    assert(json_is_false(json_object_get(reply,"passwordRequired")) && !json_object_get(reply,"token"));json_decref(reply);json_decref(input);
    json_decref(call("GET","/api/admin/catalog",NULL,NULL,0,200));
    input=json_pack("{s:b}","debugMode",1);
    json_decref(call("PUT","/api/admin/settings",NULL,input,0,200));json_decref(input);
    /* Opting out of admin login never opts out of the native queue's checks. */
    json_decref(call("GET","/api/store/session",NULL,NULL,1,403));
    json_decref(call("GET","/api/store/projection",token,NULL,1,403));
    store_api_close();assert(!store_api_init(directory));read_secret(directory,"native-token",native);
    reply=call("GET","/api/admin/auth",NULL,NULL,0,200);
    assert(json_is_false(json_object_get(reply,"passwordRequired")));json_decref(reply);
    json_decref(call("GET","/api/admin/catalog",NULL,NULL,0,200));
    json_decref(call("GET","/api/store/session",native,NULL,0,403));
    json_decref(call("GET","/api/store/session",native,NULL,1,200));
    input=json_pack("{s:b,s:s}","enabled",1,"password","abc");
    json_decref(call("POST","/api/admin/password",NULL,input,0,400));
    json_object_set_new(input,"password",json_string("four"));
    reply=call("POST","/api/admin/password",NULL,input,0,200);
    snprintf(token,sizeof(token),"%s",json_string_value(json_object_get(reply,"token")));json_decref(reply);json_decref(input);
    store_api_close();assert(!store_api_init(directory));
    reply=call("GET","/api/admin/auth",NULL,NULL,0,200);
    assert(json_is_true(json_object_get(reply,"passwordRequired")));json_decref(reply);
    json_decref(call("GET","/api/admin/catalog",token,NULL,0,401));
    input=json_pack("{s:s}","password","four");reply=call("POST","/api/admin/login",NULL,input,0,200);
    json_decref(reply);json_decref(input);
    puts("Optional passwords: open default, 4-character minimum, change, disable, restart, re-enable and native-token isolation passed");
}



static void check_original_preset(char *token, char *native, const char *password, const char *directory) {
    const char *preset="/api/admin/native-store/layout-v2/preset";
    const char *select="/api/admin/native-store/layout-v2/preset/select";
    json_t *draft=call("GET","/api/admin/native-store/layout-v2/draft",token,NULL,0,200);
    json_t *active=call("GET","/api/admin/native-store/layout-v2/active",token,NULL,0,200);
    json_t *history=call("GET","/api/admin/native-store/layout-v2/active/history",token,NULL,0,200);
    json_t *r=call("GET",preset,token,NULL,0,200);
    assert(!strcmp(json_string_value(json_object_get(r,"activePreset")),"legacy"));
    assert(json_is_true(json_object_get(r,"flexibleAvailable")));
    json_int_t revision=json_integer_value(json_object_get(r,"revision"));json_decref(r);
    json_t *input=json_pack("{s:I,s:s}","revision",revision,"preset","original");
    json_decref(call("POST",select,NULL,input,0,401));
    r=call("POST",select,token,input,0,200);
    assert(!strcmp(json_string_value(json_object_get(r,"activePreset")),"original"));json_decref(r);
    json_decref(call("POST",select,token,input,0,409));json_decref(input);
    store_api_close();assert(!store_api_init(directory));
    input=json_pack("{s:s}","password",password);r=call("POST","/api/admin/login",NULL,input,0,200);
    strcpy(token,json_string_value(json_object_get(r,"token")));json_decref(r);json_decref(input);
    read_secret(directory,"native-token",native);
    r=call("GET",preset,token,NULL,0,200);
    assert(!strcmp(json_string_value(json_object_get(r,"activePreset")),"original"));
    revision=json_integer_value(json_object_get(r,"revision"));json_decref(r);
    r=call("GET","/api/store/projection",native,NULL,1,200);
    json_t *layout=json_object_get(json_object_get(r,"storeSafe"),"nativeStoreLayoutV2");
    assert(layout && json_integer_value(json_object_get(layout,"version"))==2);
    assert(json_array_size(json_object_get(layout,"tabs"))==5);
    const char *output=getenv("STORE_ORIGINAL_PROJECTION");if(output)assert(!json_dump_file(r,output,JSON_COMPACT));
    json_decref(r);
    input=json_pack("{s:I,s:s}","revision",revision,"preset","invalid");
    json_decref(call("POST",select,token,input,0,400));
    json_object_set_new(input,"preset",json_string("flexible"));
    r=call("POST",select,token,input,0,200);
    assert(!strcmp(json_string_value(json_object_get(r,"activePreset")),"flexible"));json_decref(r);json_decref(input);
    r=call("GET","/api/admin/native-store/layout-v2/draft",token,NULL,0,200);
    assert(json_equal(draft,r));json_decref(r);json_decref(draft);
    r=call("GET","/api/admin/native-store/layout-v2/active",token,NULL,0,200);
    assert(json_equal(active,r));json_decref(r);json_decref(active);
    r=call("GET","/api/admin/native-store/layout-v2/active/history",token,NULL,0,200);
    assert(json_equal(history,r));json_decref(r);json_decref(history);
    puts("Original preset: V2 projection, restart persistence, stale/auth rejection and exact flexible draft/publication/history preservation passed");
}

static void migration_write(store_state_t *db, const char *key, const char *value) {
    int64_t revision, updated, next;
    char *old = store_state_read(db, key, &revision, &updated); free(old);
    assert(!store_state_write(db, key, revision, value, &next));
}
static void migration_expect(store_state_t *db, const char *key, const char *expected) {
    int64_t revision, updated; json_error_t error;
    char *raw = store_state_read(db, key, &revision, &updated);
    json_t *a = json_loads(raw, JSON_DECODE_ANY, &error);
    json_t *b = json_loads(expected, JSON_DECODE_ANY, &error);
    assert(a && b && json_equal(a,b)); free(raw); json_decref(a); json_decref(b);
}
static void check_default_migration(const char *directory) {
    char path[640]; snprintf(path,sizeof(path),"%s/admin.sqlite",directory);
    store_state_t db;
    json_error_t error;
    json_t *custom = json_loads(store_previous_default_v2,0,&error);
    json_object_set_new(json_array_get(json_object_get(custom,"tabs"),0),"label",json_string("My games"));
    char *custom_text = json_dumps(custom,JSON_COMPACT); json_decref(custom);
    for(int scenario=0;scenario<3;scenario++) {
        assert(!store_state_open(&db,path));
        migration_write(&db,"migration.layout-v2.r14","false");
        migration_write(&db,"layout.v2.draft",scenario==1?custom_text:store_previous_default_v2);
        migration_write(&db,"layout.v2.active",store_previous_default_v2);
        migration_write(&db,"layout.source",scenario==2 ? "\"v1\"" : "\"v2\"");
        store_state_close(&db);
        assert(!store_api_init(directory)); store_api_close();
        assert(!store_state_open(&db,path));
        migration_expect(&db,"layout.v2.draft",scenario==1?custom_text:store_default_v2);
        migration_expect(&db,"layout.v2.active",scenario==2?store_previous_default_v2:store_default_v2);
        migration_expect(&db,"migration.layout-v2.r14","true");
        // A later explicit restoration of the former layout must be respected.
        migration_write(&db,"layout.v2.active",store_previous_default_v2);
        store_state_close(&db);
        assert(!store_api_init(directory)); store_api_close();
        assert(!store_state_open(&db,path));
        migration_expect(&db,"layout.v2.active",store_previous_default_v2);
        store_state_close(&db);
    }
    free(custom_text);
    puts("R14 default migration: untouched defaults upgraded, edited draft/V1 active preserved, one-time marker honored");
}

int main(int argc, char **argv) {
    assert(!strcmp(scan_platform("CUSA12345","","smb://share/PS5/file.pkg"),"PS4"));
    assert(!strcmp(scan_platform("UNKNOWN","UP0000-PPSA12345_00-X","/PS4/file.pkg"),"PS5"));
    assert(!strcmp(scan_platform("","","smb://host/PS5/ps4/Verified/file.pkg"),"PS4"));
    assert(!strcmp(scan_platform("","", "P:\\PS5\\Verified\\file.pkg"),"PS5"));
    assert(!*scan_platform("UNKNOWN","", "/Games/PS5 edition.pkg"));

#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    assert(argc == 2 || argc == 3);
    jobs = json_array();
    for (int i = 0; i < 3; i++) {
        snprintf(packages[i].path, sizeof(packages[i].path), "smb://server/PS5/%d.pkg", i);
        strcpy(packages[i].title_id, "PPSA00001"); strcpy(packages[i].title_name, "A title");
        strcpy(packages[i].pkg_type_str, i == 0 ? "base" : i == 1 ? "update" : "dlc");
        packages[i].pkg_type = (pkg_type_t)(i + 1); packages[i].file_size = 123; packages[i].has_icon = i == 0;
    }
    assert(store_api_init(argv[1]) == 0);
    char password[65] = "test", native[65], token[65]; read_secret(argv[1], "native-token", native);
    json_t *reply = call("GET", "/api/admin/auth", NULL, NULL, 0, 200);
    assert(json_is_false(json_object_get(reply,"passwordRequired")) && json_is_false(json_object_get(reply,"initialPassword"))); json_decref(reply);
    json_decref(call("GET", "/api/admin/catalog", NULL, NULL, 0, 200));
    json_t *input = json_pack("{s:b,s:s}","enabled",1,"password","abc");
    json_decref(call("POST","/api/admin/password",NULL,input,0,400));
    json_object_set_new(input,"enabled",json_string("true"));
    json_decref(call("POST","/api/admin/password",NULL,input,0,400));
    json_object_set_new(input,"enabled",json_true());json_object_set_new(input,"password",json_string(password));
    reply=call("POST","/api/admin/password",NULL,input,0,200);
    assert(json_is_true(json_object_get(reply,"passwordRequired")) && json_is_string(json_object_get(reply,"token")));
    json_decref(reply);json_decref(input);
    json_decref(call("GET", "/api/admin/catalog", NULL, NULL, 0, 401));
    input = json_pack("{s:s}", "password", password); reply = call("POST", "/api/admin/login", NULL, input, 0, 200);
    strcpy(token, json_string_value(json_object_get(reply, "token"))); json_decref(reply); json_decref(input);
    json_decref(call("GET", "/api/admin/settings", NULL, NULL, 0, 401));
    reply = call("GET", "/api/admin/settings", token, NULL, 0, 200);
    assert(json_is_false(json_object_get(reply, "debugMode"))); json_decref(reply);
    input = json_pack("{s:s}", "debugMode", "true");
    json_decref(call("PUT", "/api/admin/settings", token, input, 0, 400)); json_decref(input);
    input = json_pack("{s:b}", "debugMode", 1);
    json_decref(call("PUT", "/api/admin/settings", NULL, input, 0, 401));
    reply = call("PUT", "/api/admin/settings", token, input, 0, 200);
    assert(json_is_true(json_object_get(reply, "debugMode"))); json_decref(reply); json_decref(input);
    reply = call("GET", "/api/admin/catalog", token, NULL, 0, 200);
    json_t *games = json_object_get(json_object_get(reply, "catalog"), "games");
    assert(json_array_size(games) == 1 && json_array_size(json_object_get(json_array_get(games, 0), "packages")) == 3);
    json_decref(reply);
    reply = call("GET", "/api/admin/native-store/layout", token, NULL, 0, 200);
    assert(json_array_size(json_object_get(reply, "products")) == 3);
    assert(!strcmp(json_string_value(json_object_get(json_array_get(json_object_get(reply, "products"), 0), "id")), "KF0000-KFCB00000_00-0B3D29013AF48C17"));
    json_t *layout = json_deep_copy(json_object_get(reply, "layout")); json_decref(reply);
    input = json_pack("{s:i,s:O}", "revision", 0, "layout", layout);
    json_decref(call("PUT", "/api/admin/native-store/layout", token, input, 0, 200));
    json_decref(call("PUT", "/api/admin/native-store/layout", token, input, 0, 409));
    json_decref(input);
    input = json_pack("{s:O}", "layout", layout);
    reply = call("POST", "/api/admin/native-store/layout/preview", token, input, 0, 200);
    assert(json_array_size(json_object_get(reply, "tabs")) == 5); json_decref(reply); json_decref(input);
    json_object_set_new(json_array_get(json_object_get(layout, "sections"), 0), "pool", json_string("bad"));
    input = json_pack("{s:i,s:O}", "revision", 1, "layout", layout);
    json_decref(call("PUT", "/api/admin/native-store/layout", token, input, 0, 400)); json_decref(input); json_decref(layout);
    char ids[3][25]; for (int i = 0; i < 3; i++) assert(store_package_id(packages[i].path, ids[i]) == 0);
    json_decref(call("GET", "/api/store/projection", token, NULL, 1, 403));
    json_decref(call("GET", "/api/store/projection", native, NULL, 0, 403));
    reply = call("GET", "/api/store/session", native, NULL, 1, 200);
    assert(json_array_size(json_object_get(json_object_get(reply, "user"), "permissions")) == 2); json_decref(reply);
    /* Auxiliary polling must not tell the helper that native auth was revoked. */
    json_decref(call("GET", "/api/store/saved", native, NULL, 1, 501));
    json_decref(call("GET", "/api/store/installs", native, NULL, 1, 501));
    json_decref(call("GET", "/api/store/saved", token, NULL, 1, 403));
    json_decref(call("GET", "/api/store/saved", native, NULL, 0, 403));
    json_decref(call("GET", "/api/store/session", native, NULL, 1, 200));
    reply = call("GET", "/api/store/projection", native, NULL, 1, 200);
    json_t *safe = json_object_get(reply, "storeSafe");
    assert(json_array_size(json_object_get(reply, "packageSelections")) == 3);
    char *visual = json_dumps(safe, JSON_COMPACT); assert(visual);
    assert(!strstr(visual, "\"packageId\"") && !strstr(visual, "smb://")); free(visual);
    check_selection(argv[1], native, reply);
    if (argc == 3) assert(json_dump_file(reply, argv[2], JSON_COMPACT) == 0);
    json_decref(reply);
    assert(!strcmp(ids[0], "75306c452f7dc365889dbbf1")); /* JavaScript contract vector. */
    input = json_pack("{s:s}", "packageId", ids[0]);
    json_decref(call("POST", "/api/store/queue", token, input, 1, 403));
    json_decref(call("POST", "/api/store/queue", native, input, 0, 403));
    reply = call("POST", "/api/store/queue", native, input, 1, 202);
    assert(!json_is_true(json_object_get(reply, "nativeAccepted"))); json_decref(reply);
    reply = call("POST", "/api/store/queue", native, input, 1, 200); json_decref(reply); assert(enqueue_calls == 1);
    json_t *job = json_array_get(jobs, 0); json_object_set_new(job, "state", json_string("installing"));
    reply = call("GET", "/api/store/queue/1", native, NULL, 1, 200);
    assert(json_is_false(json_object_get(reply, "nativeAccepted"))); json_decref(reply);
    json_object_set_new(job, "state", json_string("failed")); json_object_set_new(job, "native_result", json_integer(-2135813884));
    json_object_set_new(job, "error", json_string("Not enough free space"));
    reply = call("GET", "/api/store/queue/1", native, NULL, 1, 200);
    assert(json_is_true(json_object_get(reply, "retryable")) && json_integer_value(json_object_get(reply, "nativeResult")) == -2135813884); json_decref(reply);
    json_decref(call("POST", "/api/store/queue", native, input, 1, 202)); assert(enqueue_calls == 2); json_decref(input);
    /* An already queued base also satisfies the update/DLC admission dependency. */
    input = json_pack("{s:s}", "packageId", ids[2]);
    json_decref(call("POST", "/api/store/queue", native, input, 1, 202)); json_decref(input);
    json_array_clear(jobs);
    input = json_pack("{s:s}", "packageId", ids[2]);
    json_decref(call("POST", "/api/store/queue", native, input, 1, 409)); json_decref(input);
    input = json_pack("{s:[sss]}", "packageIds", ids[2], ids[1], ids[0]);
    reply = call("POST", "/api/store/queue", native, input, 1, 202);
    assert(json_array_size(json_object_get(reply, "jobs")) == 3);
    assert(!strcmp(json_string_value(json_object_get(json_array_get(jobs, 0), "path")), packages[0].path)); json_decref(reply);
    strcpy(packages[2].title_id, "PPSA99999"); int before = enqueue_calls;
    json_decref(call("POST", "/api/store/queue", native, input, 1, 400)); assert(enqueue_calls == before);
    json_decref(input);
    /* Exercise the native serializer with a real-size catalog, not just three
     * rows. An optional local scanner capture is never checked into the repo. */
    const char *capture = getenv("STORE_SCANNER_FIXTURE");
    json_t *fixture = capture ? json_load_file(capture, JSON_REJECT_DUPLICATES, NULL) : NULL;
    assert(!capture || json_is_array(fixture));
    const char *synthetic_count = getenv("STORE_SYNTHETIC_COUNT");
    package_count = fixture ? json_array_size(fixture) : synthetic_count ? (size_t)atoi(synthetic_count) : 1000;
    assert(package_count > 0 && package_count <= 1000);
    memset(packages, 0, sizeof(packages));
    for (size_t n = 0; n < package_count; n++) {
        pkg_detail_t *p = &packages[n];
        if (fixture) {
            json_t *row = json_array_get(fixture, n);
#define COPY_FIELD(key) do { const char *s = json_string_value(json_object_get(row, #key)); snprintf(p->key, sizeof(p->key), "%s", s ? s : ""); } while (0)
            COPY_FIELD(path); COPY_FIELD(filename); COPY_FIELD(title_id);
            COPY_FIELD(title_name); COPY_FIELD(content_id); COPY_FIELD(app_version);
#undef COPY_FIELD
            const char *kind = json_string_value(json_object_get(row, "pkg_type"));
            snprintf(p->pkg_type_str, sizeof(p->pkg_type_str), "%s", kind ? kind : "base");
            p->file_size = json_integer_value(json_object_get(row, "file_size"));
            p->total_pkg_size = json_integer_value(json_object_get(row, "total_pkg_size"));
            p->has_icon = json_is_true(json_object_get(row, "has_icon"));
            p->picture_size[0] = (uint32_t)json_integer_value(json_object_get(row,"art_rank"));
            p->pictures_checked = p->picture_size[0] != 0;
        } else {
            snprintf(p->path, sizeof(p->path), "smb://server/PS5/package-%zu.pkg", n);
            snprintf(p->title_id, sizeof(p->title_id), "PPSA%05zu", n);
            snprintf(p->title_name, sizeof(p->title_name), "Catalog regression adventure number %03zu", n);
            strcpy(p->pkg_type_str, "base"); strcpy(p->app_version, "01.000.000");
            p->has_icon = 1; p->total_pkg_size = 5000000000ULL;
        }
        p->pkg_type = !strcmp(p->pkg_type_str, "base") ? PKG_TYPE_BASE :
            !strcmp(p->pkg_type_str, "update") ? PKG_TYPE_UPDATE : PKG_TYPE_DLC;
    }
    json_decref(fixture);
    reply = call("GET", "/api/store/projection", native, NULL, 1, 200);
    safe = json_object_get(reply, "storeSafe");
    visual = json_dumps(safe, JSON_COMPACT | JSON_ENSURE_ASCII);
    assert(visual && strlen(visual) <= PKGMGR_STORE_VISUAL_BYTES);
    assert(json_array_size(json_object_get(reply, "packageSelections")) == package_count);
    printf("Native projection: %zu packages, %zu bytes\n", package_count, strlen(visual));
    free(visual);
    const char *large_output = getenv("STORE_LARGE_PROJECTION");
    if (large_output) assert(json_dump_file(reply, large_output, JSON_COMPACT) == 0);
    json_decref(reply);
    check_v2(token,native);
    store_api_close(); assert(store_api_init(argv[1]) == 0);
    json_decref(call("GET", "/api/admin/catalog", token, NULL, 0, 401));
    json_decref(call("GET", "/api/store/queue/1", native, NULL, 1, 403));
    input = json_pack("{s:s}", "password", password); reply = call("POST", "/api/admin/login", NULL, input, 0, 200);
    strcpy(token, json_string_value(json_object_get(reply, "token"))); json_decref(reply); json_decref(input);
    reply = call("GET", "/api/admin/settings", token, NULL, 0, 200);
    assert(json_is_true(json_object_get(reply, "debugMode"))); json_decref(reply);
    input = json_pack("{s:b}", "debugMode", 0);
    reply = call("PUT", "/api/admin/settings", token, input, 0, 200);
    assert(json_is_false(json_object_get(reply, "debugMode"))); json_decref(reply); json_decref(input);
    reply = call("GET", "/api/admin/native-store/layout", token, NULL, 0, 200);
    assert(json_integer_value(json_object_get(reply, "revision")) == 1); json_decref(reply);
    reply = call("GET", "/api/admin/native-store/layout-v2/active", token, NULL, 0, 200);
    assert(json_integer_value(json_object_get(reply,"revision"))==3); json_decref(reply);
    reply = call("GET", "/api/admin/native-store/layout", token, NULL, 0, 200);
    assert(!strcmp(json_string_value(json_object_get(reply,"activeSource")),"v2"));
    input = json_pack("{s:i,s:O}","revision",1,"layout",json_object_get(reply,"layout"));json_decref(reply);
    json_decref(call("PUT","/api/admin/native-store/layout",token,input,0,200));json_decref(input);
    reply = call("GET", "/api/admin/native-store/layout", token, NULL, 0, 200);
    assert(!strcmp(json_string_value(json_object_get(reply,"activeSource")),"v1"));json_decref(reply);
    check_original_preset(token,native,password,argv[1]);
    json_decref(call("POST", "/api/admin/logout", token, NULL, 0, 200));
    json_decref(call("GET", "/api/admin/catalog", token, NULL, 0, 401));
    check_password_modes(password,argv[1]);
    store_api_close(); check_default_migration(argv[1]); json_decref(jobs);
    puts("Store API: authentication, persistence, layout validation, native queue, lost-response deduplication, rejection/retry and title bundles passed");
    return 0;
}
