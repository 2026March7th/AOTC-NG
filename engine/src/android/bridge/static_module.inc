/* Included in ScarletNX library.c. The bridge serializes calls on this compiler.
   Look up immutable inputs before discovery. No JIT views, binding or private
   dispatch table are needed, including on the first build. */

void aotc_sparse(struct snx_recompiler* r) { r->sparse = 1; }

/* Dispatch recovery has no persistent cache. The instruction budget stops
   discovery after the first function, so callees retain their AOT entries.
   The caller holds the same compiler lock as aotc_static. */
struct snx_recompiled* aotc_recover(struct snx_recompiler* r, const struct snx_code_range* range, uint64_t pc) {
    char* cache = r->cache;
    r->cache = NULL;
    struct snx_recompiled* out = snx_recompile_from(r, range, 1, &pc, 1, 1, NULL, NULL);
    r->cache = cache;
    return out;
}

void aotc_counts(const struct snx_recompiler* r, uint64_t* builds, uint64_t* hits) {
    *builds = r->backend_runs;
    *hits = r->object_hits;
}

static char* static_path(struct snx_recompiler* r, const struct snx_code_range* range,
                         size_t prefix, const uint64_t* roots, size_t count) {
    if (!r->cache) return NULL;
    CacheKey k = module_key(r, r->hook_direct_calls, snx_native_code());
    key_bytes(&k, "android-static-v6", sizeof "android-static-v6");
    key_u64(&k, range->address);
    key_u64(&k, range->size);
    key_u64(&k, prefix);
    key_bytes(&k, (const void*)((uintptr_t)range->code - prefix), prefix + range->size);
    key_u64(&k, count);
    for (size_t i = 0; i < count; ++i) key_u64(&k, roots[i]);
    return snx_format("%s/%016llx%016llx.x64.objs", r->cache,
                      (unsigned long long)k.a, (unsigned long long)k.b);
}

struct snx_recompiled* aotc_static(struct snx_recompiler* r, const struct snx_code_range* range,
                                  size_t prefix, const uint64_t* roots, size_t count, int prepare, int load_only) {
    r->error[0] = 0;
    char* path = static_path(r, range, prefix, roots, count);
    if (path) {
        struct snx_recompiled* m = calloc(1, sizeof *m);
        if (!m) {
            free(path);
            fail(r, "out of memory");
            return NULL;
        }
        m->image_fd = -1;
        m->code_lo = range->address;
        m->code_hi = range->address + range->size;
        m->opt = r->opt;
        m->features = r->features;
        if (!load_cached_objects(r, m, path)) {
            ++r->object_hits;
            free(path);
            return m;
        }
        snx_recompiled_free(m);
    }
    if (load_only || (prepare && !path)) {
        fail(r, "static object missing or unusable for 0x%llx", (unsigned long long)range->address);
        free(path);
        return NULL;
    }
    r->static_prefix = prefix;
    r->static_path = path;
    r->require_save = prepare;
    struct snx_recompiled* out = snx_recompile_ranges(r, range, 1, roots, count);
    r->require_save = 0;
    r->static_path = NULL;
    r->static_prefix = 0;
    free(path);
    return out;
}
