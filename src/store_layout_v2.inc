/* Native admin V2 contract. Included after the shared catalog/layout helpers. */
static int v2_keys(json_t *o, const char *keys) {
    if (!json_is_object(o)) return 0;
    const char *key; json_t *value; char needle[96];
    json_object_foreach(o, key, value) {
        if (strlen(key) > 80) return 0;
        snprintf(needle, sizeof(needle), "|%s|", key);
        if (!strstr(keys, needle)) return 0;
    }
    return 1;
}
static int v2_enum(const char *value, const char *values) {
    char needle[80]; if (!*value || strlen(value) > 60) return 0;
    snprintf(needle, sizeof(needle), "|%s|", value); return strstr(values, needle) != NULL;
}
static int v2_id(const char *s) {
    size_t n = strlen(s); return n && n <= 40 && s[0] >= 'a' && s[0] <= 'z' &&
        strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789-") == n;
}
static int v2_text(json_t *v, size_t max, int required) {
    if (!json_is_string(v)) return 0;
    const unsigned char *s = (const unsigned char *)json_string_value(v);
    size_t n = json_string_length(v), chars = 0;
    if (strlen((const char *)s) != n || (required && (!n || s[0] == 32 || s[n-1] == 32))) return 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < 32 || s[i] == 127 || (s[i] == 0xc2 && i + 1 < n && s[i+1] >= 0x80 && s[i+1] <= 0x9f)) return 0;
        if ((s[i] & 0xc0) != 0x80) chars += s[i] >= 0xf0 ? 2 : 1;
    }
    return chars <= max;
}
static int v2_product_id(const char *id) {
    return id && strlen(id) == 36 && !strncmp(id, "KF0000-KFCB00000_00-", 20) &&
        strspn(id + 20, "0123456789ABCDEF") == 16;
}
static int v2_validate(json_t *layout, json_t *products) {
    json_t *tabs = json_object_get(layout, "tabs");
    if (!v2_keys(layout, "|version||tabs|") || !json_is_integer(json_object_get(layout, "version")) ||
        json_integer_value(json_object_get(layout, "version")) != 2 || !json_is_array(tabs) ||
        !json_array_size(tabs) || json_array_size(tabs) > 12) return 0;
    size_t ti, si, n, m, total = 0; int visible = 0; json_t *tab, *section, *item, *other;
    json_array_foreach(tabs, ti, tab) {
        json_t *sections = json_object_get(tab, "sections"); int section_visible = 0;
        if (!v2_keys(tab, "|id||label||visible||sections|") || !v2_id(str(tab, "id")) || !v2_text(json_object_get(tab,"id"),40,1) ||
            !v2_text(json_object_get(tab, "label"), 40, 1) || !json_is_boolean(json_object_get(tab, "visible")) ||
            !json_is_array(sections) || !json_array_size(sections) || json_array_size(sections) > 20) return 0;
        json_array_foreach(tabs, n, other) if (n != ti && !strcmp(str(tab,"id"),str(other,"id"))) return 0;
        total += json_array_size(sections);
        json_array_foreach(sections, si, section) {
            json_t *placement = json_object_get(section, "layout"), *limit = json_object_get(section, "limit");
            if (!json_object_get(section, "headline")) json_object_set_new(section, "headline", json_string(""));
            if (!v2_keys(section, "|id||type||title||headline||summary||visible||layout||featuredProductId||artworkMode||pool||pinnedProductIds||excludedProductIds||includeNew||limit|") ||
                !v2_id(str(section,"id")) || !v2_text(json_object_get(section,"id"),40,1) || !v2_enum(str(section,"type"),"|hero||banner||shelf||grid|") ||
                !v2_text(json_object_get(section,"title"),80,1) || !v2_text(json_object_get(section,"headline"),80,0) ||
                !v2_text(json_object_get(section,"summary"),280,0) || !json_is_boolean(json_object_get(section,"visible")) ||
                !json_is_boolean(json_object_get(section,"includeNew")) ||
                !v2_keys(placement,"|width||height||columns|") ||
                !v2_enum(str(placement,"width"),"|full||half||third|") ||
                !v2_enum(str(placement,"height"),"|compact||standard||tall|") ||
                !json_is_integer(json_object_get(placement,"columns")) || json_integer_value(json_object_get(placement,"columns")) < 2 ||
                json_integer_value(json_object_get(placement,"columns")) > 6 ||
                !v2_enum(str(section,"artworkMode"),"|auto||campaign||hero||cover|") ||
                !v2_enum(str(section,"pool"),"|auto||all||base||ps5||ps4||update||dlc||extras|") ||
                (!json_is_null(limit) && (!json_is_integer(limit) || json_integer_value(limit) < 1 || json_integer_value(limit) > 100))) return 0;
            json_array_foreach(sections,n,other) if (n != si && !strcmp(str(section,"id"),str(other,"id"))) return 0;
            const char *featured = str(section,"featuredProductId");
            if (!v2_text(json_object_get(section,"featuredProductId"),36,0) || (*featured &&
                (!v2_product_id(featured) || (products && !product_by_id(products,featured))))) return 0;
            const char *lists[] = {"pinnedProductIds", "excludedProductIds"};
            for (int l = 0; l < 2; l++) {
                json_t *list = json_object_get(section,lists[l]);
                if (!json_is_array(list) || json_array_size(list) > (l ? 50u : 12u)) return 0;
                json_array_foreach(list,n,item) {
                    const char *id = json_string_value(item);
                    if (!v2_product_id(id) || json_string_length(item) != 36 || (products && !product_by_id(products,id))) return 0;
                    json_array_foreach(list,m,other) if (m != n && json_equal(item,other)) return 0;
                    if (l && (!strcmp(id,featured) || has_id(json_object_get(section,"pinnedProductIds"),id))) return 0;
                }
            }
            if (products && json_array_size(products) &&
                json_array_size(json_object_get(section,"excludedProductIds")) >= json_array_size(products)) return 0;
            if (json_is_true(json_object_get(section,"visible"))) {
                section_visible++;
                if (json_is_true(json_object_get(tab,"visible")) && !json_is_true(json_object_get(section,"includeNew")) &&
                    !json_array_size(json_object_get(section,"pinnedProductIds"))) return 0;
            }
        }
        if (json_is_true(json_object_get(tab,"visible"))) { if (!section_visible) return 0; visible++; }
    }
    char *body = json_dumps(layout, JSON_COMPACT); size_t bytes = body ? strlen(body) : 0; free(body);
    return visible && total <= 96 && bytes && bytes <= 65536;
}
/* Upgrade only untouched seeded layouts. Keep the previous publication in history.
 * A marker makes restoring that publication later an intentional user choice. */
static int v2_upgrade_defaults(void) {
    int64_t revision, updated, next;
    json_t *done = document("migration.layout-v2.r14", json_null(), &revision, &updated);
    if (!done) return 500;
    if (json_is_true(done)) { json_decref(done); return 0; }
    json_decref(done);
    json_t *old = parse(store_previous_default_v2), *fresh = parse(store_default_v2);
    int64_t source_rev, source_updated;
    json_t *source = document("layout.source", json_null(), &source_rev, &source_updated);
    int active_v2 = json_is_string(source) && !strcmp(json_string_value(source), "v2");
    json_decref(source);
    const char *keys[] = {"layout.v2.draft", "layout.v2.active"};
    int rc = 0;
    for (int i = 0; i < 2 && !rc; i++) {
        if (i && !active_v2) continue;
        int64_t current, stamp;
        json_t *value = document(keys[i], json_null(), &current, &stamp);
        if (!value) rc = 500;
        else if (json_equal(value, old)) rc = save(keys[i], fresh, current, &next);
        json_decref(value);
    }
    json_decref(old); json_decref(fresh);
    return rc ? rc : save("migration.layout-v2.r14", json_true(), revision, &next);
}

/* Seed from the current V1 curation, using generated stable section IDs/types. */
static json_t *v2_seed(void) {
    json_t *seed = parse(store_default_v2), *defaults = parse(store_default_layout);
    int64_t revision, updated; json_t *current = document("layout.v1",defaults,&revision,&updated);
    size_t ti, si, i; json_t *tab, *section, *old;
    json_array_foreach(json_object_get(seed,"tabs"),ti,tab) {
        const char *stock_id = str(json_array_get(json_object_get(defaults,"tabs"),ti),"id");
        json_array_foreach(json_object_get(current,"tabs"),i,old) if (!strcmp(str(old,"id"),stock_id)) {
            json_object_set(tab,"label",json_object_get(old,"label")); json_object_set(tab,"visible",json_object_get(old,"visible"));
        }
        size_t slot = 0;
        json_array_foreach(json_object_get(defaults,"sections"),si,section) {
            const char *key = str(section,"key");
            if (strncmp(key,stock_id,strlen(stock_id)) || key[strlen(stock_id)] != '/') continue;
            json_t *target = json_array_get(json_object_get(tab,"sections"),slot++);
            json_array_foreach(json_object_get(current,"sections"),i,old) if (!strcmp(str(old,"key"),key)) {
                const char *fields[] = {"title","headline","summary","visible","featuredProductId","artworkMode","pool","pinnedProductIds","excludedProductIds","includeNew","limit"};
                for (size_t f=0;f<sizeof(fields)/sizeof(*fields);f++) json_object_set(target,fields[f],json_object_get(old,fields[f]));
            }
        }
    }
    json_decref(defaults); json_decref(current); return seed;
}
static const char *v2_pool(json_t *tab, json_t *section, json_t *seed, json_t *rules, json_t *defaults) {
    const char *pool = str(section,"pool"); if (strcmp(pool,"auto")) return pool;
    size_t ti, si, i; json_t *t, *s, *stock;
    json_array_foreach(json_object_get(seed,"tabs"),ti,t) if (!strcmp(str(t,"id"),str(tab,"id"))) {
        json_array_foreach(json_object_get(t,"sections"),si,s) if (!strcmp(str(s,"id"),str(section,"id"))) {
            size_t slot=0; const char *id = str(json_array_get(json_object_get(defaults,"tabs"),ti),"id");
            json_array_foreach(json_object_get(defaults,"sections"),i,stock) {
                const char *key = str(stock,"key");
                if (!strncmp(key,id,strlen(id)) && key[strlen(id)]=='/' && slot++ == si) {
                    const char *p = str(json_object_get(rules,key),"pool"); if (*p) return p;
                }
            }
        }
    }
    return !strcmp(str(section,"type"),"grid") ? "all" : "base";
}
/* Catalog disappearance must never make the entire published layout invalid. */
static json_t *v2_reconcile(json_t *layout, json_t *products, json_t *missing) {
    json_t *result = json_deep_copy(layout), *seed = parse(store_default_v2), *rules = parse(store_preview_rules), *defaults = parse(store_default_layout);
    size_t ti, si, i; json_t *tab, *section; int visible = 0;
    json_array_foreach(json_object_get(result,"tabs"),ti,tab) {
        int rows=0;
        json_array_foreach(json_object_get(tab,"sections"),si,section) {
            const char *pool=v2_pool(tab,section,seed,rules,defaults);
            json_object_set_new(section,"pool",json_string(pool));
            const char *fields[]={"pinnedProductIds","excludedProductIds"};
            for(int f=0;f<2;f++) {
                json_t *list=json_object_get(section,fields[f]);
                for(i=json_array_size(list);i>0;i--) {
                    const char *id=json_string_value(json_array_get(list,i-1));
                    if (!product_by_id(products,id)) {
                        if (missing && !has_id(missing,id)) json_array_append_new(missing,json_string(id));
                        json_array_remove(list,i-1);
                    }
                }
            }
            const char *id=str(section,"featuredProductId");
            if (*id && !product_by_id(products,id)) {
                if(missing && !has_id(missing,id)) json_array_append_new(missing,json_string(id));
                json_object_set_new(section,"featuredProductId",json_string(""));
            }
            if (!json_is_true(json_object_get(section,"includeNew")) && !json_array_size(json_object_get(section,"pinnedProductIds")))
                json_object_set_new(section,"visible",json_false());
            rows += json_is_true(json_object_get(section,"visible"));
        }
        if(!rows) json_object_set_new(tab,"visible",json_false());
        visible += json_is_true(json_object_get(tab,"visible"));
    }
    if(!visible) {
        json_t *browse=json_deep_copy(json_array_get(json_object_get(seed,"tabs"),json_array_size(json_object_get(seed,"tabs"))-1));
        /* Select the known browse grid, regardless of default tab ordering. */
        json_array_foreach(json_object_get(seed,"tabs"),ti,tab) if(!strcmp(str(tab,"id"),"browse")) {
            json_decref(browse); browse=json_deep_copy(tab); break;
        }
        json_t *sections=json_object_get(browse,"sections");
        for(i=json_array_size(sections);i>0;i--) if(strcmp(str(json_array_get(sections,i-1),"type"),"grid")) json_array_remove(sections,i-1);
        json_object_set_new(result,"tabs",json_pack("[o]",browse));
    }
    json_decref(seed);json_decref(rules);json_decref(defaults);return result;
}
static json_t *v2_preview(json_t *layout,json_t *products) {
    json_t *resolved=v2_reconcile(layout,products,NULL), *tabs=json_array(); size_t ti,si,pi; json_t *tab,*section,*p;
    json_array_foreach(json_object_get(resolved,"tabs"),ti,tab) {
        if(!json_is_true(json_object_get(tab,"visible"))) continue;
        json_t *out=json_deep_copy(tab),*sections=json_array();json_object_set_new(out,"sections",sections);json_array_append_new(tabs,out);
        json_array_foreach(json_object_get(tab,"sections"),si,section) {
            if(!json_is_true(json_object_get(section,"visible"))) continue;
            json_t *items=json_array(),*pins=json_object_get(section,"pinnedProductIds");
            json_array_foreach(pins,pi,p) { json_t *found=product_by_id(products,json_string_value(p));if(found)json_array_append(items,found); }
            if(json_is_true(json_object_get(section,"includeNew"))) json_array_foreach(products,pi,p)
                if(in_pool(p,str(section,"pool")) && !has_id(pins,str(p,"id")) && !has_id(json_object_get(section,"excludedProductIds"),str(p,"id")))json_array_append(items,p);
            json_int_t limit=json_integer_value(json_object_get(section,"limit"));
            if(!limit && (!strcmp(str(section,"type"),"hero") || !strcmp(str(section,"type"),"banner")))limit=1;
            if(limit)while(json_array_size(items)>(size_t)limit)json_array_remove(items,json_array_size(items)-1);
            json_t *featured=json_array_size(items)?product_by_id(products,str(section,"featuredProductId")):NULL;
            if(!featured)featured=json_array_get(items,0);
            json_t *row=json_deep_copy(section);json_object_set(row,"featured",featured?featured:json_null());json_object_set_new(row,"items",items);json_array_append_new(sections,row);
        }
    }
    json_decref(resolved);return tabs;
}
static int v2_transport_supported(json_t *layout, json_t *products) {
    json_t *resolved = v2_reconcile(layout, products, NULL);
    store_projection_stats_t stats;
    json_t *projection = store_projection_build(products, resolved, &stats);
    int supported = projection != NULL;
    json_decref(projection); json_decref(resolved);
    return supported;
}
static void v2_capabilities(json_t *out) {
    json_object_set_new(out,"nativeSupported",json_false()); /* V1 compilation is a separate legacy operation. */
    json_object_set_new(out,"nativeCompatibility",json_pack("{s:b,s:s}","supported",0,"reason","Use Publish flexible layout for the native V2 renderer."));
    json_object_set_new(out,"v2TransportSupported",json_true());
}
/* Only the Original landing page is curated. Its category responses and the
 * package lists still use the complete, ungrouped catalog. */
static const char *original_game_key(json_t *p) {
    const char *name=str(p,"titleName");
    return *name ? name : str(p,"titleGroup");
}

static json_t *original_artwork_index(void) {
    json_t *index=json_object();
    size_t count=pkg_scanner_get_count();
    for (size_t i=0;i<count;i++) {
        pkg_detail_t pkg;
        char id[25],url[80];
        if (pkg_scanner_get_at(i,&pkg) || !pkg.has_icon || store_package_id(pkg.path,id)) continue;
        snprintf(url,sizeof(url),"/api/art/pkgmgr-%s.png",id);
        json_object_set_new(index,url,json_integer(store_art_quality(&pkg,id)));
    }
    return index;
}

static size_t original_capacity(const char *id) {
    if (strstr(id,"-carousel-") || strstr(id,"-mosaic-")) return 6;
    if (strstr(id,"-pair-") || strstr(id,"-duo-")) return 2;
    if (strstr(id,"-grid-")) return 10;
    if (strstr(id,"-trio-")) return 3;
    if (strstr(id,"-billboard-") || strstr(id,"-campaign-") || strstr(id,"-spotlight-")) return 1;
    return 4;
}

static json_t *original_preset(json_t *products) {
    json_t *layout=parse(store_original_v2), *offsets=parse(store_original_offsets);
    json_t *quality=original_artwork_index(), *featured=json_object(), *shown=json_object();
    size_t ti,si,pi;
    json_t *tab,*section,*p;
    int has_base=0;
    json_array_foreach(products,pi,p) if (in_pool(p,"base")) { has_base=1; break; }
    /* Reserve the platform-specific heroes first, then full banners and the
     * carousel, then cover rows. An unrestricted slot should not take the
     * only PS4 backdrop before the PS4 section gets a chance to use it. */
    for (int pass=0;pass<4;pass++) json_array_foreach(json_object_get(layout,"tabs"),ti,tab) {
        json_array_foreach(json_object_get(tab,"sections"),si,section) {
            const char *id=str(section,"id");
            if (!has_base && !strcmp(str(section,"pool"),"base"))
                json_object_set_new(section,"pool",json_string("all"));
            const char *pool=str(section,"pool");
            size_t capacity=original_capacity(id);
            int platform=!strcmp(pool,"ps4") || !strcmp(pool,"ps5");
            int slot=capacity==1 ? (platform ? 0 : 1) : strstr(id,"-carousel-") ? 2 : 3;
            if (pass!=slot) continue;
            json_t *matches=json_array(), *pins=json_object_get(section,"pinnedProductIds");
            json_array_foreach(products,pi,p)
                if (in_pool(p,pool)) json_array_append(matches,p);
            size_t count=json_array_size(matches);
            size_t offset=(size_t)json_integer_value(json_object_get(offsets,id));
            json_t *row=json_object();
            for (size_t j=0;j<capacity && j<count;j++) {
                int best=-1;
                json_t *pick=NULL;
                for (size_t k=0;k<count;k++) {
                    p=json_array_get(matches,(offset+k)%count);
                    const char *key=original_game_key(p);
                    if (json_object_get(row,key)) continue;
                    int art=(int)json_integer_value(json_object_get(quality,str(p,"coverUrl")));
                    int uses=(int)json_integer_value(json_object_get(shown,key));
                    int score=(!strcmp(str(p,"kind"),"base") ? 12 : 0) - uses;
                    if (slot<3) {
                        /* A confirmed missing backdrop is the last resort.
                         * If all real art has been used, try untested games. */
                        score+=art*100 + (art>=2 ? 400 : 0) -
                            150*(int)json_integer_value(json_object_get(featured,key));
                    } else {
                        score+=(art ? 100 : 0) - 20*uses;
                    }
                    if (!pick || score>best) { best=score; pick=p; }
                }
                if (!pick) break;
                const char *key=original_game_key(pick);
                json_array_append(pins,json_object_get(pick,"id"));
                json_object_set_new(row,key,json_true());
                json_object_set_new(shown,key,json_integer(1+json_integer_value(json_object_get(shown,key))));
                if (slot<3) json_object_set_new(featured,key,json_integer(1+json_integer_value(json_object_get(featured,key))));
            }
            json_decref(row); json_decref(matches);
        }
    }
    json_decref(quality); json_decref(featured); json_decref(shown); json_decref(offsets);
    return layout;
}
static int v2_api(const char *method,const char *url,json_t *input,json_t **out) {
    const char *prefix="/api/admin/native-store/layout-v2/";
    if(strncmp(url,prefix,strlen(prefix)))return 0;
    const char *route=url+strlen(prefix); int get=!strcmp(method,"GET"),put=!strcmp(method,"PUT"),post=!strcmp(method,"POST");
    int active=!strncmp(route,"active",6);const char *key=active?"layout.v2.active":"layout.v2.draft";
    int64_t revision=0,updated=0,expected=0,next=0;int rc=200;
    json_t *products=editor_products(),*seed=v2_seed(),*layout=NULL;
    if(!products || !seed){rc=503;goto done;}
    if(!strcmp(route,"preset") || !strcmp(route,"preset/select")) {
        int selecting=!strcmp(route,"preset/select");
        if((selecting && !post) || (!selecting && !get)){rc=405;goto done;}
        json_t *selection=document("layout.source",json_null(),&revision,&updated);
        int64_t saved_revision,saved_updated;
        json_t *saved=document("layout.v2.active",json_null(),&saved_revision,&saved_updated);
        int available=v2_validate(saved,NULL);
        if(!selection || !saved){json_decref(selection);json_decref(saved);rc=500;goto done;}
        if(selecting) {
            const char *preset=str(input,"preset");
            if(!revision_input(input,"revision",&expected) ||
               (strcmp(preset,"original") && strcmp(preset,"flexible"))){rc=400;}
            else if(expected!=revision){rc=409;}
            else if(!strcmp(preset,"flexible") && !available){rc=409;}
            else {
                json_t *candidate=!strcmp(preset,"original")?original_preset(products):json_incref(saved);
                if(!v2_transport_supported(candidate,products)) rc=413;
                else {
                    json_t *next_source=json_string(!strcmp(preset,"original")?"original":"v2");
                    rc=save("layout.source",next_source,expected,&next);
                    if(!rc){json_decref(selection);selection=json_incref(next_source);revision=next;rc=200;}
                    json_decref(next_source);
                }
                json_decref(candidate);
            }
        }
        if(rc==200) {
            const char *source=json_is_string(selection)?json_string_value(selection):"v1";
            layout=original_preset(products);
            *out=json_pack("{s:I,s:s,s:b,s:O,s:o}","revision",(json_int_t)revision,
                "activePreset",!strcmp(source,"original")?"original":!strcmp(source,"v2")?"flexible":"legacy",
                "flexibleAvailable",available,"layout",layout,"tabs",v2_preview(layout,products));
        }
        json_decref(selection);json_decref(saved);goto done;
    }
    if(!strcmp(route,"draft/preview")) {
        if(!post){rc=405;goto done;}
        layout=json_deep_copy(json_object_get(input,"layout"));
        if(!v2_validate(layout,products)){rc=400;goto done;}
        *out=json_pack("{s:o}","tabs",v2_preview(layout,products));v2_capabilities(*out);
        json_object_set_new(*out,"v2TransportSupported",json_boolean(v2_transport_supported(layout,products)));
        goto done;
    }
    if(!strcmp(route,"active/history")) {
        if(!get){rc=405;goto done;}
        char *history=store_state_history(&state,key);layout=document(key,seed,&revision,&updated);
        if(!history || !layout){free(history);rc=500;goto done;}
        *out=json_pack("{s:I,s:o}","currentRevision",(json_int_t)revision,"items",parse(history));free(history);goto done;
    }
    if(!strcmp(route,"active/publish")) {
        if(!post){rc=405;goto done;}
        int64_t draft_revision;
        if(!revision_input(input,"draftRevision",&draft_revision)||!revision_input(input,"activeRevision",&expected)){rc=400;goto done;}
        layout=document("layout.v2.draft",seed,&revision,&updated);
        if(revision!=draft_revision){rc=409;goto done;}
        if(!v2_validate(layout,products)){rc=400;goto done;}
        /* Admission checks the complete serialized transport before touching active state. */
        json_t *resolved=v2_reconcile(layout,products,NULL);store_projection_stats_t stats;
        json_t *projection=store_projection_build(products,resolved,&stats);json_decref(resolved);
        if(!projection){rc=413;goto done;}json_decref(projection);
        rc=save(key,layout,expected,&next);if(rc)goto done;revision=next;updated=(int64_t)time(NULL)*1000;
    } else if(!strcmp(route,"active/rollback")) {
        if(!post){rc=405;goto done;}int64_t source;
        if(!revision_input(input,"activeRevision",&expected)||!revision_input(input,"sourceRevision",&source)){rc=400;goto done;}
        /* Read history first, reconcile missing catalog IDs, and validate its transport. */
        sqlite3_stmt *query=NULL;
        if(sqlite3_prepare_v2(state.db,"SELECT payload FROM history WHERE name=? AND revision=?",-1,&query,NULL)!=SQLITE_OK){rc=500;goto done;}
        sqlite3_bind_text(query,1,key,-1,SQLITE_STATIC);sqlite3_bind_int64(query,2,source);
        int step=sqlite3_step(query);if(step==SQLITE_ROW)layout=parse((const char*)sqlite3_column_text(query,0));
        sqlite3_finalize(query);if(!layout){rc=step==SQLITE_DONE?404:500;goto done;}
        if(!v2_validate(layout,NULL)){rc=400;goto done;}
        json_t *resolved=v2_reconcile(layout,products,NULL);store_projection_stats_t stats;
        json_t *projection=store_projection_build(products,resolved,&stats);json_decref(resolved);
        if(!projection){rc=413;goto done;}json_decref(projection);
        rc=save(key,layout,expected,&next);if(rc)goto done;revision=next;updated=(int64_t)time(NULL)*1000;
    } else if(!strcmp(route,"draft") || !strcmp(route,"active")) {
        if(put && !active) {
            if(!revision_input(input,"revision",&expected)){rc=400;goto done;}
            layout=json_deep_copy(json_object_get(input,"layout"));
            if(!v2_validate(layout,products)){rc=400;goto done;}
            rc=save(key,layout,expected,&next);if(rc)goto done;revision=next;updated=(int64_t)time(NULL)*1000;
        } else if(get) {
            layout=document(key,seed,&revision,&updated);
            /* Repair the empty placeholder saved by the early integration on read. */
            if(!v2_validate(layout,NULL)){json_decref(layout);layout=json_deep_copy(seed);}
        } else {rc=405;goto done;}
    } else {rc=501;goto done;}
    json_t *missing=json_array(),*resolved=v2_reconcile(layout,products,missing);
    *out=json_pack("{s:I,s:I,s:O,s:O,s:o,s:o}","revision",(json_int_t)revision,"updatedAt",(json_int_t)updated,
        "layout",layout,"products",products,"tabs",v2_preview(layout,products),"missingProductIds",missing);
    json_decref(resolved);v2_capabilities(*out);
    json_object_set_new(*out,"v2TransportSupported",json_boolean(v2_transport_supported(layout,products)));
    rc=200;
done:
    json_decref(layout);json_decref(products);json_decref(seed);return rc;
}
