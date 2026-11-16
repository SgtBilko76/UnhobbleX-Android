// par_bl2_ue3.c - native access to Borderlands 2's Unreal Engine 3 objects, the first step of running BL2's Enhanced effects without the mod SDK
// (docs/BL2_NATIVE_EFFECTS.md).  Offsets and layouts are for the Steam Borderlands2.exe (27,452,248 bytes, PE timestamp 0x62E434E8), measured in the
// running game; any other build leaves all of this off.  Step 1 reads names, objects, classes, properties and functions; step 2 hooks
// ProcessEvent and CallFunction with pre/post callbacks; step 3 calls functions and constructs objects.  PXPAR_BL2_UE3=1 installs the hooks
// and runs a self-test against the measured values.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "par_bl2_ue3.h"

extern void logf_(const char* fmt, ...);

enum {                                                      // module offsets
    RVA_GOBJECTS = 0x1682BD0, RVA_GNAMES = 0x16407F4,
    RVA_PROCESS_EVENT = 0x192BD0, RVA_CALL_FUNCTION = 0x1926E0, RVA_CONSTRUCT_OBJECT = 0xCA5F0, RVA_FIND_OBJECT = 0xB7500, RVA_FRAME_STEP = 0x183770,
    RVA_GMALLOC = 0x15F29A4, RVA_MALLOC_VTABLE = 0x1254800,     // the FMalloc* global and its allocator's vtable (FExec::Exec, Malloc, Realloc, Free, ...)
    IMAGE_SIZE = 0x1B36000, IMAGE_TIMESTAMP = 0x62E434E8
};
enum {                                                      // field offsets
    O_FLAGS = 0x08, O_INDEX = 0x20, O_OUTER = 0x28, O_NAME = 0x2C, O_CLASS = 0x34,
    NAME_TEXT = 0x10,
    F_NEXT = 0x3C,
    S_SUPER = 0x48, S_CHILDREN = 0x4C,
    C_DEFAULT = 0x158,
    P_DIM = 0x40, P_SIZE = 0x44, P_FLAGS = 0x48, P_OFFSET = 0x60, P_EXTRA = 0x80,    // P_EXTRA: PropertyClass / Struct / Inner / FieldMask
    FN_FLAGS = 0x8C, FN_INATIVE = 0x90, FN_NUMPARAMS = 0x9D, FN_PARAMSSIZE = 0x9E, FN_RETOFF = 0xA0
};
#define AT(p, off, T) (*(T*)((unsigned char*)(p) + (off)))

typedef struct { void** data; int count, max; } TArray;
static unsigned char* g_base;
static TArray *g_objects, *g_names;

// The build check: image size and timestamp, and the SEH prologue (push ebp / mov ebp,esp / push -1 / push) at the functions later steps hook or call.
int bl2_ue3_build_ok(void)
{
    static int checked, ok;
    if (checked) return ok;
    checked = 1;
    unsigned char* b = (unsigned char*)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    if (nt->OptionalHeader.SizeOfImage != IMAGE_SIZE || nt->FileHeader.TimeDateStamp != IMAGE_TIMESTAMP) return 0;
    static const unsigned rvas[] = { RVA_PROCESS_EVENT, RVA_CALL_FUNCTION, RVA_CONSTRUCT_OBJECT, RVA_FIND_OBJECT };
    static const unsigned char prologue[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68 };
    for (int i = 0; i < 4; ++i)
        if (memcmp(b + rvas[i], prologue, sizeof(prologue)) && b[rvas[i]] != 0xE9) return 0;   // (0xE9: already detoured, by the SDK)
    // FFrame::Step: Code = [ecx+18h]; the token indexes GNatives
    static const unsigned char step[] = { 0x55, 0x8B, 0xEC, 0x8B, 0x41, 0x18, 0x0F, 0xB6, 0x10, 0x40, 0x89, 0x41, 0x18 };
    if (memcmp(b + RVA_FRAME_STEP, step, sizeof(step))) return 0;
    g_base = b; g_objects = (TArray*)(b + RVA_GOBJECTS); g_names = (TArray*)(b + RVA_GNAMES);
    return ok = 1;
}

// ------------------------------------------------------------------------------------------------ names
const char* ue_name_text(int index)
{
    if (index < 0 || index >= g_names->count || !g_names->data[index]) return NULL;
    return (const char*)g_names->data[index] + NAME_TEXT;
}
// the FName index of `text` (number 0), -1 when the name table has no such entry
int ue_find_name(const char* text)
{
    for (int i = 0; i < g_names->count; ++i) if (g_names->data[i] && !_stricmp((const char*)g_names->data[i] + NAME_TEXT, text)) return i;
    return -1;
}
// "Name" or "Name_N" into buf
const char* ue_name(void* obj, char* buf, int cap)
{
    const char* t = ue_name_text(AT(obj, O_NAME, int));
    int number = AT(obj, O_NAME + 4, int);
    if (!t) t = "?";
    if (number > 0) snprintf(buf, cap, "%s_%d", t, number - 1); else snprintf(buf, cap, "%s", t);
    return buf;
}
// compares obj's name with s ("Name" or "Name_N") without building a string
static int name_is(void* obj, const char* s, size_t len)
{
    const char* t = ue_name_text(AT(obj, O_NAME, int));
    int number = AT(obj, O_NAME + 4, int);
    if (!t) return 0;
    size_t tl = strlen(t);
    if (_strnicmp(t, s, tl)) return 0;
    if (number == 0) return tl == len;
    char suffix[16]; int n = snprintf(suffix, sizeof(suffix), "_%d", number - 1);
    return tl + n == len && !_strnicmp(s + tl, suffix, n);
}
void* ue_class(void* obj) { return AT(obj, O_CLASS, void*); }
void* ue_outer(void* obj) { return AT(obj, O_OUTER, void*); }
void* ue_outermost(void* obj) { while (obj && ue_outer(obj)) obj = ue_outer(obj); return obj; }

// "Package.Group.Object" / "Package.Class:Sub" into buf (Outer chain joined by '.'; the separator kind is not checked by lookups)
const char* ue_path(void* obj, char* buf, int cap)
{
    void* chain[16]; int n = 0;
    for (void* o = obj; o && n < 16; o = ue_outer(o)) chain[n++] = o;
    buf[0] = 0;
    for (int i = n - 1; i >= 0; --i) {
        char part[128]; ue_name(chain[i], part, sizeof(part));
        size_t l = strlen(buf);
        snprintf(buf + l, cap - (int)l, "%s%s", i == n - 1 ? "" : ".", part);
    }
    return buf;
}

// ------------------------------------------------------------------------------------------------ objects
// path components, last first, matched against the object and its outers
static int path_matches(void* obj, const char* path)
{
    const char* end = path + strlen(path);
    void* o = obj;
    while (end > path) {
        const char* start = end;
        while (start > path && start[-1] != '.' && start[-1] != ':') --start;
        if (!o || !name_is(o, start, (size_t)(end - start))) return 0;
        o = ue_outer(o);
        end = start > path ? start - 1 : start;
    }
    return o == NULL;                                       // the whole outer chain was named
}
static int class_is(void* obj, const char* cls)
{
    void* c = ue_class(obj);
    return c && name_is(c, cls, strlen(cls));
}
// The object of class `cls` (exact class name, not a subclass; NULL: any class) at `path`; NULL when not loaded.
void* ue_find_object(const char* cls, const char* path)
{
    const char* last = path + strlen(path);
    while (last > path && last[-1] != '.' && last[-1] != ':') --last;
    size_t ll = strlen(last);
    for (int i = 0; i < g_objects->count; ++i) {
        void* o = g_objects->data[i];
        if (o && name_is(o, last, ll) && (!cls || class_is(o, cls)) && path_matches(o, path)) return o;
    }
    return NULL;
}
UeArray* ue_objects(void) { return (UeArray*)g_objects; }
// obj is still the object at its index in the object table (a weak reference: destroyed and collected objects leave it)
int ue_alive(void* obj) { int i = obj ? AT(obj, O_INDEX, int) : -1; return i >= 0 && i < g_objects->count && g_objects->data[i] == obj; }
void* ue_find_class(const char* name)
{
    size_t l = strlen(name);
    for (int i = 0; i < g_objects->count; ++i) {
        void* o = g_objects->data[i];
        if (o && name_is(o, name, l) && class_is(o, "Class")) return o;
    }
    return NULL;
}
// A property of a class or struct (its own or inherited), by name; NULL when there is none.
void* ue_find_prop(void* strct, const char* name)
{
    size_t l = strlen(name);
    for (void* s = strct; s; s = AT(s, S_SUPER, void*))
        for (void* f = AT(s, S_CHILDREN, void*); f; f = AT(f, F_NEXT, void*)) {
            char cn[64];
            if (name_is(f, name, l) && strstr(ue_name(ue_class(f), cn, sizeof(cn)), "Property")) return f;
        }
    return NULL;
}
// A function of a class (its own or inherited), by name; NULL when there is none.
void* ue_find_func(void* cls, const char* name)
{
    size_t l = strlen(name);
    for (void* s = cls; s; s = AT(s, S_SUPER, void*))
        for (void* f = AT(s, S_CHILDREN, void*); f; f = AT(f, F_NEXT, void*))
            if (name_is(f, name, l) && class_is(f, "Function")) return f;
    return NULL;
}
// obj's class is class_name or derives from it
int ue_is_a(void* obj, const char* class_name)
{
    size_t l = strlen(class_name);
    for (void* c = obj ? ue_class(obj) : NULL; c; c = AT(c, S_SUPER, void*)) if (name_is(c, class_name, l)) return 1;
    return 0;
}
int ue_prop_offset(void* prop) { return AT(prop, P_OFFSET, int); }
int ue_prop_size(void* prop) { return AT(prop, P_SIZE, int); }
int ue_prop_dim(void* prop) { return AT(prop, P_DIM, int); }
void* ue_prop_extra(void* prop) { return AT(prop, P_EXTRA, void*); }

// A property's value is plain (copied by memcpy): no array, string, map, delegate or interface, which own allocations or need the engine to copy them.
static int plain_struct(void* strct, int depth);
static int plain_value(void* prop, int depth)
{
    char b[64];
    ue_name(ue_class(prop), b, sizeof(b));
    if (!strcmp(b, "StructProperty")) return plain_struct(AT(prop, P_EXTRA, void*), depth + 1);
    return strcmp(b, "ArrayProperty") && strcmp(b, "StrProperty") && strcmp(b, "MapProperty") && strcmp(b, "DelegateProperty") && strcmp(b, "InterfaceProperty");
}
static int plain_struct(void* strct, int depth)
{
    char b[64];
    for (void* s = strct; s && depth < 6; s = AT(s, S_SUPER, void*))
        for (void* f = AT(s, S_CHILDREN, void*); f; f = AT(f, F_NEXT, void*))
            if (strstr(ue_name(ue_class(f), b, sizeof(b)), "Property") && !plain_value(f, depth)) return 0;
    return depth < 6;
}
// copy_authored (the former tools/bl2_stress_scene.py): src's editable values into dst, the same class: every property outside Core.Object that is neither
// native nor transient (flags 0x1000 / 0x2000), so no native pointer or runtime state comes along.  Plain values, and arrays and strings of
// plain elements (into dst's own allocation), are copied; anything else stops the copy (0, its name in *bad) rather than share a buffer.
int ue_copy_authored(void* src, void* dst, char* bad, int cap)
{
    char b[64];
    if (ue_class(src) != ue_class(dst)) { snprintf(bad, cap, "(different classes)"); return 0; }
    for (void* s = ue_class(src); s; s = AT(s, S_SUPER, void*)) {
        if (!_stricmp(ue_name(ue_outermost(s), b, sizeof(b)), "Core")) break;
        for (void* f = AT(s, S_CHILDREN, void*); f; f = AT(f, F_NEXT, void*)) {
            ue_name(ue_class(f), b, sizeof(b));
            if (!strstr(b, "Property") || (AT(f, P_FLAGS, unsigned long long) & 0x3000)) continue;
            unsigned char *from = (unsigned char*)src + ue_prop_offset(f), *to = (unsigned char*)dst + ue_prop_offset(f);
            if (!strcmp(b, "BoolProperty")) {
                unsigned mask = AT(f, P_EXTRA, unsigned);
                *(unsigned*)to = (*(unsigned*)to & ~mask) | (*(unsigned*)from & mask);
            } else if (plain_value(f, 0)) {
                memcpy(to, from, (size_t)AT(f, P_SIZE, int) * AT(f, P_DIM, int));
            } else if (AT(f, P_DIM, int) == 1 && (!strcmp(b, "StrProperty") || (!strcmp(b, "ArrayProperty") && plain_value(AT(f, P_EXTRA, void*), 0)))) {
                UeArray* a = (UeArray*)from;
                if (!ue_array_assign((UeArray*)to, a->data, a->count, !strcmp(b, "StrProperty") ? 2 : AT(AT(f, P_EXTRA, void*), P_SIZE, int))) {
                    snprintf(bad, cap, "%s (allocation)", ue_name(f, b, sizeof(b))); return 0;
                }
            } else { ue_name(f, bad, cap); return 0; }
        }
    }
    return 1;
}

// Development aid: a class's or struct's properties into the log (own and inherited, Core.Object's left out), structs and array elements expanded.
void ue_dump_struct(void* strct, int depth)
{
    char a[128], b[64], c[128];
    for (void* s = strct; s; s = AT(s, S_SUPER, void*)) {
        if (!_stricmp(ue_name(s, a, sizeof(a)), "Object")) break;
        for (void* f = AT(s, S_CHILDREN, void*); f; f = AT(f, F_NEXT, void*)) {
            ue_name(ue_class(f), b, sizeof(b));
            if (!strstr(b, "Property")) continue;
            void* extra = AT(f, P_EXTRA, void*);
            c[0] = 0;
            if (!strcmp(b, "StructProperty") || !strcmp(b, "ObjectProperty") || !strcmp(b, "ClassProperty")) ue_name(extra, c, sizeof(c));
            else if (!strcmp(b, "ArrayProperty") && extra) { char d[64]; snprintf(c, sizeof(c), "%s", ue_name(ue_class(extra), d, sizeof(d))); }
            else if (!strcmp(b, "BoolProperty")) snprintf(c, sizeof(c), "mask 0x%x", AT(f, P_EXTRA, unsigned));
            char owner[64];
            logf_("bl2/ue3: %*s%-30s %-16s +0x%03x size %3d dim %d flags 0x%08llx %s (%s)", depth * 2, "", ue_name(f, a, sizeof(a)), b,
                  ue_prop_offset(f), AT(f, P_SIZE, int), AT(f, P_DIM, int), AT(f, P_FLAGS, unsigned long long), c, ue_name(s, owner, sizeof(owner)));
            if (depth < 3) {
                ue_name(ue_class(f), b, sizeof(b));
                if (!strcmp(b, "StructProperty")) ue_dump_struct(extra, depth + 1);
                else if (!strcmp(b, "ArrayProperty") && extra && class_is(extra, "StructProperty")) ue_dump_struct(AT(extra, P_EXTRA, void*), depth + 1);
            }
        }
    }
}

// ------------------------------------------------------------------------------------------------ hooks (step 2)
// UObject::ProcessEvent(UFunction*, void* Parms, void* Result) runs events the engine calls (ticks, PlayerTick); UObject::CallFunction(FFrame&,
// void* Result, UFunction*) runs calls made from script (SpawnEmitter from the impact code).  Both are __thiscall with three stack arguments
// (ret 0Ch), which __fastcall with an unused edx matches.  A callback gets the object, the function and, for ProcessEvent, the parameter block;
// for CallFunction it gets the caller's FFrame instead (script arguments are evaluated by the callee, so there is no block yet).
typedef void (__fastcall *ProcessEventFn)(void* self, void* edx, void* func, void* parms, void* result);
typedef void (__fastcall *CallFunctionFn)(void* self, void* edx, void* stack, void* result, void* func);
static ProcessEventFn g_process_event;                     // trampolines: the original function, or the hook of whoever detoured it first
static CallFunctionFn g_call_function;

typedef struct { void* volatile func; int via; ue_pre_fn pre; ue_post_fn post; void* ctx; const char* name; } Hook;
static Hook g_hooks[32];
static volatile LONG g_hook_count;
static void (*volatile g_call_observer)(void* func);       // self-test census of CallFunction traffic

enum { CPF_PARM = 0x80, CPF_RETURN = 0x400, ARGS_MAX = 512 };
// Registers a callback; any thread.  The entry is complete before the count that publishes it.  UE_ARGS (script calls' arguments as a parameter
// block) needs parameters of plain values: the block is not destroyed, so a string or array argument would leak.
int ue_add_hook(void* func, int via, ue_pre_fn pre, ue_post_fn post, void* ctx, const char* name)
{
    LONG i = g_hook_count;
    if (!func || i >= (LONG)(sizeof(g_hooks) / sizeof(g_hooks[0]))) return 0;
    if (via & UE_ARGS) {
        int plain = ue_params_size(func) <= ARGS_MAX;
        for (void* p = AT(func, S_CHILDREN, void*); plain && p && (AT(p, P_FLAGS, unsigned long long) & CPF_PARM); p = AT(p, F_NEXT, void*)) plain = plain_value(p, 0);
        if (!plain) { logf_("bl2/ue3: hook %s: the arguments are not plain values; not hooked", name); return 0; }
    }
    g_hooks[i].via = via; g_hooks[i].pre = pre; g_hooks[i].post = post; g_hooks[i].ctx = ctx; g_hooks[i].name = name;
    g_hooks[i].func = func;
    MemoryBarrier();
    InterlockedIncrement(&g_hook_count);
    return 1;
}

// A callback that faults is switched off (its entry no longer matches any function) instead of taking the game down.
static int run_pre(Hook* h, void* obj, void* func, void* parms, void* result)
{
    __try { return h->pre(obj, func, parms, result, h->ctx); }
    __except (EXCEPTION_EXECUTE_HANDLER) { h->func = NULL; logf_("bl2/ue3: hook %s faulted (pre) and is off", h->name); return 0; }
}
static void run_post(Hook* h, void* obj, void* func, void* parms, void* result)
{
    __try { h->post(obj, func, parms, result, h->ctx); }
    __except (EXCEPTION_EXECUTE_HANDLER) { h->func = NULL; logf_("bl2/ue3: hook %s faulted (post) and is off", h->name); }
}
// the hooks registered for (func, via): pre callbacks now, post callbacks listed for after the original
static int dispatch_pre(void* obj, void* func, int via, void* parms, void* result, Hook** posts, int* nposts)
{
    int block = 0; LONG n = g_hook_count;
    *nposts = 0;
    for (LONG i = 0; i < n; ++i) {
        Hook* h = &g_hooks[i];
        if (h->func != func || !(h->via & via)) continue;
        if (h->pre && run_pre(h, obj, func, parms, result)) block = 1;
        if (h->post && *nposts < 8) posts[(*nposts)++] = h;
    }
    return block;
}
static void __fastcall process_event_hook(void* self, void* edx, void* func, void* parms, void* result)
{
    Hook* posts[8]; int nposts = 0;
    if (g_hook_count && dispatch_pre(self, func, UE_PROCESS_EVENT, parms, result, posts, &nposts)) return;
    g_process_event(self, edx, func, parms, result);
    for (int i = 0; i < nposts; ++i) if (posts[i]->func) run_post(posts[i], self, func, parms, result);
}
// The arguments of a script call, read as the mod SDK does (FFrame::extract_current_args): each parameter expression is stepped (FFrame::Step,
// in the caller's context) into the block, then the code pointer is put back, so the call itself evaluates them again (an argument with side
// effects runs twice, as under the SDK).  FFrame: Node 0x10, Object 0x14, Code 0x18.  0 when the frame does not look like one.
enum { FRAME_NODE = 0x10, FRAME_OBJECT = 0x14, FRAME_CODE = 0x18, EX_END_FUNCTION_PARMS = 0x16 };
typedef void (__fastcall *StepFn)(void* frame, void* edx, void* context, void* result);
static int is_object(void* o) { int i = o ? AT(o, O_INDEX, int) : -1; return i >= 0 && i < g_objects->count && g_objects->data[i] == o; }
static int frame_args(void* stack, void* func, unsigned char* parms)
{
    void* context = AT(stack, FRAME_OBJECT, void*);
    unsigned char* code = AT(stack, FRAME_CODE, unsigned char*);
    if (!is_object(AT(stack, FRAME_NODE, void*)) || !is_object(context) || !code || ue_params_size(func) > ARGS_MAX) return 0;
    memset(parms, 0, ue_params_size(func));
    for (void* p = AT(func, S_CHILDREN, void*); p && *AT(stack, FRAME_CODE, unsigned char*) != EX_END_FUNCTION_PARMS; p = AT(p, F_NEXT, void*)) {
        unsigned long long flags = AT(p, P_FLAGS, unsigned long long);
        if (!(flags & CPF_PARM)) break;
        if (!(flags & CPF_RETURN)) ((StepFn)(g_base + RVA_FRAME_STEP))(stack, NULL, context, parms + ue_prop_offset(p));
    }
    AT(stack, FRAME_CODE, unsigned char*) = code;
    return 1;
}
// A blocked script call still consumes its arguments, as a native does with P_FINISH: each parameter expression is stepped (into a scratch
// block) and the end-of-parameters token skipped.  Left in place, the caller would run the argument bytecode as its next statements and hang
// or crash.  Strings and arrays stepped into the scratch block are not freed (a small leak per blocked call).
static void skip_args(void* stack, void* func)
{
    unsigned char scratch[4096];
    void* context = AT(stack, FRAME_OBJECT, void*);
    if (!is_object(AT(stack, FRAME_NODE, void*)) || !is_object(context) || ue_params_size(func) > (int)sizeof(scratch)) return;
    memset(scratch, 0, sizeof(scratch));
    for (void* p = AT(func, S_CHILDREN, void*); p && *AT(stack, FRAME_CODE, unsigned char*) != EX_END_FUNCTION_PARMS; p = AT(p, F_NEXT, void*)) {
        unsigned long long flags = AT(p, P_FLAGS, unsigned long long);
        if (!(flags & CPF_PARM)) break;
        if (!(flags & CPF_RETURN)) ((StepFn)(g_base + RVA_FRAME_STEP))(stack, NULL, context, scratch + ue_prop_offset(p));
    }
    if (*AT(stack, FRAME_CODE, unsigned char*) == EX_END_FUNCTION_PARMS) ++AT(stack, FRAME_CODE, unsigned char*);
}
static void __fastcall call_function_hook(void* self, void* edx, void* stack, void* result, void* func)
{
    Hook* posts[8]; void* post_parms[8]; int nposts = 0, block = 0, have_args = 0;
    unsigned char args[ARGS_MAX];
    if (g_call_observer) g_call_observer(func);
    for (LONG i = 0, n = g_hook_count; i < n; ++i) {
        Hook* h = &g_hooks[i];
        if (h->func != func || !(h->via & UE_CALL_FUNCTION)) continue;
        void* parms = stack;
        if (h->via & UE_ARGS) {
            if (!have_args) have_args = frame_args(stack, func, args) ? 1 : -1;
            if (have_args < 0) continue;
            parms = args;
        }
        if (h->pre && run_pre(h, self, func, parms, result)) block = 1;
        if (h->post && nposts < 8) { post_parms[nposts] = parms; posts[nposts++] = h; }
    }
    if (block) { skip_args(stack, func); return; }
    g_call_function(self, edx, stack, result, func);
    for (int i = 0; i < nposts; ++i) if (posts[i]->func) run_post(posts[i], self, func, post_parms[i], result);
}

// jmp hook over the function's first 5 bytes.  Stock BL2 starts both functions with push ebp / mov ebp,esp / push -1 (5 bytes, no relative
// operands): the trampoline runs those and jumps back.  A player's mod SDK detours the same two functions before BL2 loads this DLL; then the
// first instruction is its jmp, and the trampoline continues to its hook, which ends in the original.  (An SDK that detours after us relocates
// our jmp the same way.)  The 5 bytes are replaced by one 8-byte compare-exchange (the functions are 16-byte aligned), so no thread can run a
// half-written instruction.
static void* detour(unsigned char* f, void* hook, const char* name)
{
    static const unsigned char stock[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF };
    unsigned char* t = (unsigned char*)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t || ((UINT_PTR)f & 7)) return NULL;
    int chained = f[0] == 0xE9;
    if (chained) {
        unsigned char* target = f + 5 + *(int*)(f + 1);
        t[0] = 0xE9; *(int*)(t + 1) = (int)(target - (t + 5));
    } else if (!memcmp(f, stock, sizeof(stock))) {
        memcpy(t, f, 5); t[5] = 0xE9; *(int*)(t + 6) = (int)((f + 5) - (t + 10));
    } else { VirtualFree(t, 0, MEM_RELEASE); logf_("bl2/ue3: %s starts with unexpected bytes; not hooked", name); return NULL; }
    DWORD old;
    if (!VirtualProtect(f, 8, PAGE_EXECUTE_READWRITE, &old)) return NULL;
    LONGLONG cur = *(volatile LONGLONG*)f, next = cur;
    unsigned char* nb = (unsigned char*)&next;
    nb[0] = 0xE9; *(int*)(nb + 1) = (int)((unsigned char*)hook - (f + 5));
    LONGLONG was = InterlockedCompareExchange64((volatile LONGLONG*)f, next, cur);
    VirtualProtect(f, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 8);
    if (was != cur) { logf_("bl2/ue3: %s changed while being hooked; not hooked", name); return NULL; }
    logf_("bl2/ue3: %s hooked (%s)", name, chained ? "after the mod SDK's detour" : "stock entry");
    return t;
}
// ------------------------------------------------------------------------------------------------ calls and construction (step 3)
// Game thread only (from a hook callback).  A call goes through ProcessEvent with the function's parameter block: ParamsSize bytes, each
// parameter at its property offset, the return value at ReturnValueOffset.  Calls go through the trampoline, so a player's SDK hooks see them
// as they see any call, and ours are not re-entered.
enum { UE_NO_RETURN = 0xFFFF };
int ue_params_size(void* func) { return AT(func, FN_PARAMSSIZE, unsigned short); }
// the parameter `name` of `func`: its slot in `parms`, and its property (for a bool's bit mask) in *prop_out
void* ue_param(void* func, unsigned char* parms, const char* name, void** prop_out)
{
    size_t l = strlen(name);
    for (void* p = AT(func, S_CHILDREN, void*); p; p = AT(p, F_NEXT, void*))
        if (name_is(p, name, l)) { if (prop_out) *prop_out = p; return parms + ue_prop_offset(p); }
    return NULL;
}
// the index-th parameter's slot (declaration order), NULL past the last
void* ue_param_at(void* func, unsigned char* parms, int index)
{
    for (void* p = AT(func, S_CHILDREN, void*); p; p = AT(p, F_NEXT, void*))
        if (AT(p, P_FLAGS, unsigned long long) & CPF_PARM) { if (!index--) return parms + ue_prop_offset(p); }
        else break;
    return NULL;
}
// the index-th parameter's property, NULL past the last
void* ue_param_prop(void* func, int index)
{
    for (void* p = AT(func, S_CHILDREN, void*); p; p = AT(p, F_NEXT, void*))
        if (AT(p, P_FLAGS, unsigned long long) & CPF_PARM) { if (!index--) return p; }
        else break;
    return NULL;
}
int ue_set_bool_param(void* func, unsigned char* parms, const char* name, int value)
{
    void* prop; unsigned* slot = (unsigned*)ue_param(func, parms, name, &prop);
    if (!slot) return 0;
    unsigned mask = AT(prop, P_EXTRA, unsigned);
    *slot = value ? (*slot | mask) : (*slot & ~mask);
    return 1;
}
void* ue_return_value(void* func, unsigned char* parms)
{
    unsigned off = AT(func, FN_RETOFF, unsigned short);
    return off == UE_NO_RETURN ? NULL : parms + off;
}
// ProcessEvent refuses functions with a native index (iNative: Abs, SetPhysics, ...), which script reaches through its bytecode instead.  The
// index is cleared for the call and put back: bytecode dispatches by the index in the bytecode, not this field, and calls are game-thread only.
void ue_call(void* obj, void* func, unsigned char* parms)
{
    unsigned short* native_index = &AT(func, FN_INATIVE, unsigned short), saved = *native_index;
    *native_index = 0;
    if (g_process_event) g_process_event(obj, NULL, func, parms, NULL);
    else ((ProcessEventFn)(g_base + RVA_PROCESS_EVENT))(obj, NULL, func, parms, NULL);
    *native_index = saved;
}
// The same call through ProcessEvent's entry, so hooks (ours and a player's SDK) see it as they see the game's own calls: for test aids.
void ue_call_hooked(void* obj, void* func, unsigned char* parms)
{
    unsigned short* native_index = &AT(func, FN_INATIVE, unsigned short), saved = *native_index;
    *native_index = 0;
    ((ProcessEventFn)(g_base + RVA_PROCESS_EVENT))(obj, NULL, func, parms, NULL);
    *native_index = saved;
}

// StaticConstructObject(UClass*, UObject* Outer, FName Name, EObjectFlags (64-bit), UObject* Template, FOutputDevice* Error,
// UObject* SubobjectRoot, FObjectInstancingGraph*), cdecl (arguments read up to [ebp+2Ch]).  Name index 0 is "None": the engine picks a
// unique "Class_N".  The Python bridge used flags 0x4004; 0x4000 (RF_RootSet) keeps the object from garbage collection until cleared.
typedef void* (__cdecl *ConstructFn)(void* cls, void* outer, int name_index, int name_number, unsigned long long flags, void* tmpl,
                                     void* error, void* subobject_root, void* instance_graph);
void* ue_construct(void* cls, void* outer, unsigned long long flags, void* tmpl)
{
    return ((ConstructFn)(g_base + RVA_CONSTRUCT_OBJECT))(cls, outer, 0, 0, flags, tmpl, NULL, NULL, NULL);
}
unsigned long long* ue_flags(void* obj) { return &AT(obj, O_FLAGS, unsigned long long); }

// GMalloc and its vtable (FExec::Exec, Malloc, Realloc, Free), only while it is the allocator these offsets were measured on; with another one in
// place engine buffers are left alone (a small leak, not a crash) and nothing is allocated.
static void** gmalloc(void** m_out)
{
    void* m = AT(g_base, RVA_GMALLOC, void*);
    void** vt = m ? *(void***)m : NULL;
    if ((unsigned char*)vt != g_base + RVA_MALLOC_VTABLE) {
        static int warned;
        if (!warned++) logf_("bl2/ue3: unexpected GMalloc allocator (vtable %p); engine buffers are not freed or grown", (void*)vt);
        return NULL;
    }
    *m_out = m;
    return vt;
}
// appFree: Free(p), slot 3 (thiscall, ret 4), for the engine's allocations handed out to us (a returned FString's buffer)
typedef void (__fastcall *FreeFn)(void* self, void* edx, void* p);
void ue_free(void* p)
{
    void* m; void** vt = p ? gmalloc(&m) : NULL;
    if (vt) ((FreeFn)vt[3])(m, NULL, p);
}
// appMalloc: Malloc(Count, Alignment), slot 1 (thiscall, ret 8), for buffers the engine may later grow or free (an FString argument); NULL
// when GMalloc is not the measured allocator
typedef void* (__fastcall *MallocFn)(void* self, void* edx, unsigned count, unsigned alignment);
void* ue_alloc(unsigned size)
{
    void* m; void** vt = gmalloc(&m);
    return vt ? ((MallocFn)vt[1])(m, NULL, size, 8) : NULL;
}
// TArray assignment, as script assigns an array of plain elements: grown through Realloc(Original, Count, Alignment) (slot 2, thiscall, ret 0Ch)
// when it does not fit, never shrunk.  The allocator faults on alignment 0 while holding its lock, which hangs every other thread.  src must not point into a's own buffer.
typedef void* (__fastcall *ReallocFn)(void* self, void* edx, void* p, unsigned count, unsigned alignment);
int ue_array_assign(UeArray* a, const void* src, int n, int elem)
{
    if (n < 0 || elem <= 0) return 0;
    if (n > a->max) {
        void* m; void** vt = gmalloc(&m);
        void* p = vt ? ((ReallocFn)vt[2])(m, NULL, a->data, (unsigned)(n * elem), 8) : NULL;   // alignment 8, as every engine call passes
        if (!p) return 0;
        a->data = (void**)p; a->max = n;
    }
    if (n) memcpy(a->data, src, (size_t)n * elem);
    a->count = n;
    return 1;
}

int bl2_ue3_install_hooks(void)
{
    static int done, ok;
    if (done) return ok;
    done = 1;
    if (!bl2_ue3_build_ok()) return 0;
    g_process_event = (ProcessEventFn)detour(g_base + RVA_PROCESS_EVENT, (void*)process_event_hook, "ProcessEvent");
    if (!g_process_event) return 0;
    g_call_function = (CallFunctionFn)detour(g_base + RVA_CALL_FUNCTION, (void*)call_function_hook, "CallFunction");
    return ok = g_call_function != NULL;
}

// ------------------------------------------------------------------------------------------------ self-test (PXPAR_BL2_UE3=1)
static int g_fail;
static void expect(const char* what, long long got, long long want)
{
    if (got != want) ++g_fail;
    logf_("bl2/ue3:   %-46s %lld%s", what, got, got == want ? "" : " MISMATCH");
    if (got != want) logf_("bl2/ue3:     expected %lld", want);
}
static void* prop_of(const char* cls, const char* name)
{
    void* c = ue_find_class(cls);
    void* p = c ? ue_find_prop(c, name) : NULL;
    if (!p) { ++g_fail; logf_("bl2/ue3:   %s.%s not found", cls, name); }
    return p;
}

static void self_test(void* engine)
{
    char a[256], b[256];
    logf_("bl2/ue3: self-test: %d objects, %d names; engine %p %s (%s)", g_objects->count, g_names->count, engine,
          ue_path(engine, a, sizeof(a)), ue_name(ue_class(engine), b, sizeof(b)));
    expect("engine InternalIndex points back", g_objects->data[AT(engine, O_INDEX, int)] == engine, 1);
    void* p;
    if ((p = prop_of("GameEngine", "GamePlayers"))) {
        expect("GameEngine.GamePlayers offset", ue_prop_offset(p), 1164);
        expect("  is an ArrayProperty", class_is(p, "ArrayProperty"), 1);
        logf_("bl2/ue3:   GamePlayers inner: %s", ue_name(ue_class(AT(p, P_EXTRA, void*)), a, sizeof(a)));
    }
    if ((p = prop_of("Controller", "Pawn"))) expect("Controller.Pawn offset", ue_prop_offset(p), 400);
    if ((p = prop_of("WorldInfo", "MyEmitterPool"))) expect("WorldInfo.MyEmitterPool offset", ue_prop_offset(p), 1104);
    if ((p = prop_of("Actor", "Location"))) {
        expect("Actor.Location offset", ue_prop_offset(p), 96);
        expect("  element size", AT(p, P_SIZE, int), 12);
        logf_("bl2/ue3:   Location struct: %s", ue_name(AT(p, P_EXTRA, void*), a, sizeof(a)));
    }
    if ((p = prop_of("PlayerController", "bCinematicMode"))) {
        expect("PlayerController.bCinematicMode offset", ue_prop_offset(p), 1656);
        expect("  bit mask", AT(p, P_EXTRA, unsigned), 0x20000);
    }
    void* f = ue_find_object("Function", "Engine.EmitterPool:SpawnEmitter");
    if (!f) { ++g_fail; logf_("bl2/ue3:   Engine.EmitterPool:SpawnEmitter not found"); }
    else {
        expect("SpawnEmitter FunctionFlags", AT(f, FN_FLAGS, unsigned), 0x24401);
        expect("  NumParams", AT(f, FN_NUMPARAMS, unsigned char), 9);
        expect("  ParamsSize", AT(f, FN_PARAMSSIZE, unsigned short), 52);
        expect("  ReturnValueOffset", AT(f, FN_RETOFF, unsigned short), 48);
        for (void* q = AT(f, S_CHILDREN, void*); q; q = AT(q, F_NEXT, void*))
            logf_("bl2/ue3:     param %-24s %-18s offset %d", ue_name(q, a, sizeof(a)), ue_name(ue_class(q), b, sizeof(b)), ue_prop_offset(q));
    }
    void* tick = ue_find_object("Function", "WillowGame.WillowGameViewportClient:Tick");
    expect("WillowGameViewportClient:Tick found", tick != NULL, 1);
    // the local player's controller, the way the bridge reaches it: engine.GamePlayers[0].Actor
    void* gp = prop_of("GameEngine", "GamePlayers"), *actor = prop_of("Player", "Actor");
    if (gp && actor) {
        TArray* players = (TArray*)((unsigned char*)engine + ue_prop_offset(gp));
        void* pc = players->count > 0 && players->data[0] ? AT(players->data[0], ue_prop_offset(actor), void*) : NULL;
        logf_("bl2/ue3:   GamePlayers: %d; player 0 controller %s", players->count, pc ? ue_path(pc, a, sizeof(a)) : "(none yet)");
    }
    logf_("bl2/ue3: self-test %s (%d mismatch%s)", g_fail ? "FAILED" : "passed", g_fail, g_fail == 1 ? "" : "es");
}

// Hook test: probes count pre and post calls; the viewport tick's DeltaTime (its first parameter) must add up to the time waited.
typedef struct { volatile LONG pre, post; float seconds; } Probe;
static int probe_pre(void* obj, void* func, void* parms, void* result, void* ctx) { InterlockedIncrement(&((Probe*)ctx)->pre); return 0; }
static void probe_post(void* obj, void* func, void* parms, void* result, void* ctx) { InterlockedIncrement(&((Probe*)ctx)->post); }
static void tick_post(void* obj, void* func, void* parms, void* result, void* ctx)
{
    Probe* p = (Probe*)ctx;
    InterlockedIncrement(&p->post);
    p->seconds += *(float*)parms;                           // (game thread only)
}
enum { CENSUS = 1024 };
static void* volatile g_census_fn[CENSUS];
static volatile LONG g_census_n[CENSUS], g_census_total;
static void census(void* f)
{
    InterlockedIncrement(&g_census_total);
    unsigned h = (unsigned)(((UINT_PTR)f >> 4) % CENSUS);
    for (int k = 0; k < 16; ++k) {
        unsigned i = (h + k) % CENSUS;
        void* cur = g_census_fn[i];
        if (!cur) cur = InterlockedCompareExchangePointer((void* volatile*)&g_census_fn[i], f, NULL);
        if (!cur || cur == f) { InterlockedIncrement(&g_census_n[i]); return; }
    }
}
static void hook_test(void)
{
    static Probe tick, player, called;
    char a[256], b[64];
    if (!g_call_function) { ++g_fail; logf_("bl2/ue3: hooks were not installed"); return; }
    void* vt = ue_find_object("Function", "WillowGame.WillowGameViewportClient:Tick");
    void* pt = ue_find_object("Function", "WillowGame.WillowPlayerController:PlayerTick");
    DWORD start = GetTickCount();
    ue_add_hook(vt, UE_PROCESS_EVENT, probe_pre, tick_post, &tick, "test.ViewportTick");
    ue_add_hook(pt, UE_PROCESS_EVENT, probe_pre, probe_post, &player, "test.PlayerTick");
    g_call_observer = census;
    Sleep(5000);
    g_call_observer = NULL;
    int best = -1;
    for (int i = 0; i < CENSUS; ++i) if (g_census_fn[i] && (best < 0 || g_census_n[i] > g_census_n[best])) best = i;
    logf_("bl2/ue3: hooks: %ld script calls through CallFunction in 5 s; most frequent:", g_census_total);
    for (int shown = 0, last = 0x7fffffff; shown < 5; ++shown) {
        int top = -1;
        for (int i = 0; i < CENSUS; ++i) if (g_census_fn[i] && g_census_n[i] < last && (top < 0 || g_census_n[i] > g_census_n[top])) top = i;
        if (top < 0) break;
        logf_("bl2/ue3:   %7ld  %s (%s)", g_census_n[top], ue_path(g_census_fn[top], a, sizeof(a)), ue_name(ue_class(g_census_fn[top]), b, sizeof(b)));
        last = g_census_n[top];
    }
    if (best >= 0) {
        expect("most frequent script call is a Function", class_is(g_census_fn[best], "Function"), 1);
        ue_add_hook(g_census_fn[best], UE_CALL_FUNCTION, probe_pre, probe_post, &called, "test.ScriptCall");
    }
    Sleep(5000);
    float waited = (GetTickCount() - start) / 1000.f;
    logf_("bl2/ue3: hooks: viewport tick pre %ld post %ld, DeltaTime sum %.2f s over %.2f s; PlayerTick pre %ld post %ld; script call pre %ld post %ld",
          tick.pre, tick.post, tick.seconds, waited, player.pre, player.post, called.pre, called.post);
    expect("viewport tick hooked (post calls > 100)", tick.post > 100, 1);
    expect("  pre and post calls match", tick.pre - tick.post <= 1 && tick.post - tick.pre <= 1, 1);
    expect("  DeltaTime adds up to the time waited", tick.seconds > waited * 0.8f && tick.seconds < waited * 1.1f, 1);
    expect("script call hooked (post calls > 0)", called.post > 0, 1);
    expect("  pre and post calls match", called.pre - called.post <= 2 && called.post - called.pre <= 2, 1);
}

// Call and construction test (step 3): run once on the game thread from the viewport tick, then signalled back to the test thread.
static HANDLE g_call_test_done;
static volatile LONG g_call_test_started;
static float call_float(void* obj, const char* path, const char* p1, const void* v1, int s1, const char* p2, const void* v2, const char* p3, const void* v3)
{
    unsigned char parms[64] = { 0 };
    void* f = ue_find_object("Function", path);
    if (!f || ue_params_size(f) > (int)sizeof(parms)) { ++g_fail; logf_("bl2/ue3:   %s not callable here", path); return -1.f; }
    if (p1) memcpy(ue_param(f, parms, p1, NULL), v1, s1);
    if (p2) memcpy(ue_param(f, parms, p2, NULL), v2, 4);
    if (p3) memcpy(ue_param(f, parms, p3, NULL), v3, 4);
    ue_call(obj, f, parms);
    return *(float*)ue_return_value(f, parms);
}
static void map_name(void* world, int prefix, char* out, int cap)
{
    unsigned char parms[32] = { 0 };
    void* f = ue_find_object("Function", "Engine.WorldInfo:GetMapName");
    out[0] = 0;
    if (!f || !world) { ++g_fail; logf_("bl2/ue3:   GetMapName not callable here"); return; }
    ue_set_bool_param(f, parms, "bIncludePrefix", prefix);
    ue_call(world, f, parms);
    TArray* s = (TArray*)ue_return_value(f, parms);        // FString: wchar_t data, count with the terminator; the engine's allocation (not freed here)
    if (s->data && s->count > 0) WideCharToMultiByte(CP_UTF8, 0, (wchar_t*)s->data, -1, out, cap, NULL, NULL);
}
static void call_test(void* engine)
{
    char a[256], b[256];
    // static native functions, called on any object: a float, three ints, a struct by value
    float minus = -2.5f; int v = 17, lo = 0, hi = 10; float vec[3] = { 3, 4, 0 };
    void* fabs_ = ue_find_object("Function", "Core.Object:Abs"), *fphys = ue_find_object("Function", "Engine.Actor:SetPhysics");
    expect("Abs native index (0x90)", fabs_ ? AT(fabs_, FN_INATIVE, unsigned short) : -1, 186);
    logf_("bl2/ue3:   SetPhysics native index %d", fphys ? AT(fphys, FN_INATIVE, unsigned short) : -1);
    float abs_ = call_float(engine, "Core.Object:Abs", "A", &minus, 4, NULL, NULL, NULL, NULL);
    expect("call Abs(-2.5) * 10", (long long)(abs_ * 10), 25);
    float clamp = 0; { unsigned char parms[32] = { 0 }; void* f = ue_find_object("Function", "Core.Object:Clamp");
        if (f) { *(int*)ue_param(f, parms, "V", NULL) = v; *(int*)ue_param(f, parms, "A", NULL) = lo; *(int*)ue_param(f, parms, "B", NULL) = hi;
                 ue_call(engine, f, parms); clamp = (float)*(int*)ue_return_value(f, parms); } }
    expect("call Clamp(17, 0, 10)", (long long)clamp, 10);
    float len = call_float(engine, "Core.Object:VSize", "A", vec, sizeof(vec), NULL, NULL, NULL, NULL);
    expect("call VSize((3,4,0)) * 10", (long long)(len * 10 + 0.5f), 50);
    // script and native functions on the player's controller and world, as the bridge calls them
    void* gp = ue_find_prop(ue_find_class("GameEngine"), "GamePlayers"), *actor = ue_find_prop(ue_find_class("Player"), "Actor");
    TArray* players = (TArray*)((unsigned char*)engine + ue_prop_offset(gp));
    void* pc = players->count > 0 && players->data[0] ? AT(players->data[0], ue_prop_offset(actor), void*) : NULL;
    if (pc) {
        float fov = call_float(pc, "WillowGame.WillowPlayerController:GetFOVAngle", NULL, NULL, 0, NULL, NULL, NULL, NULL);
        logf_("bl2/ue3:   GetFOVAngle() = %.1f", fov);
        expect("call GetFOVAngle() in 30..150", fov > 30 && fov < 150, 1);
        void* world = AT(pc, ue_prop_offset(ue_find_prop(ue_find_class("Actor"), "WorldInfo")), void*);
        map_name(world, 1, a, sizeof(a)); map_name(world, 0, b, sizeof(b));
        logf_("bl2/ue3:   GetMapName(true) = \"%s\", GetMapName(false) = \"%s\"", a, b);
        expect("call GetMapName returned a name", a[0] != 0, 1);
    } else { ++g_fail; logf_("bl2/ue3:   no player controller for the call test"); }
    // construction: a ParticleSystem in the transient package, then one from it as the template (property values carried over)
    void* cls = ue_find_class("ParticleSystem"), *transient = ue_find_object("Package", "Transient");
    void* fps = cls ? ue_find_prop(cls, "UpdateTime_FPS") : NULL;
    void* first = cls && transient ? ue_construct(cls, transient, 0x4004, NULL) : NULL;
    if (!first || !fps) { ++g_fail; logf_("bl2/ue3:   construction failed (class %p, transient %p, property %p, object %p)", cls, transient, fps, first); return; }
    logf_("bl2/ue3:   constructed %s (%s), flags 0x%llx", ue_path(first, a, sizeof(a)), ue_name(ue_class(first), b, sizeof(b)), *ue_flags(first));
    expect("constructed object's class", ue_class(first) == cls, 1);
    expect("  outer is the transient package", ue_outer(first) == transient, 1);
    expect("  flags include 0x4004", (*ue_flags(first) & 0x4004) == 0x4004, 1);
    expect("  in the object table", g_objects->data[AT(first, O_INDEX, int)] == first, 1);
    AT(first, ue_prop_offset(fps), float) = 123.f;
    void* second = ue_construct(cls, transient, 0x4004, first);
    expect("constructed from a template", second != NULL && second != first, 1);
    if (second) {
        expect("  template's UpdateTime_FPS carried over", (long long)AT(second, ue_prop_offset(fps), float), 123);
        *ue_flags(second) &= ~0x4000ull;
    }
    *ue_flags(first) &= ~0x4000ull;                         // unpinned: garbage collection may take both
}
static void call_test_tick(void* obj, void* func, void* parms, void* result, void* ctx)
{
    if (InterlockedExchange(&g_call_test_started, 1)) return;
    call_test(ctx);
    SetEvent(g_call_test_done);
}

static DWORD WINAPI self_test_thread(void* unused)
{
    // The engine object appears once the engine has started; the test only reads, from this thread, so a table being resized mid-read is caught.
    for (int tries = 0; tries < 360; ++tries) {
        Sleep(500);
        __try {
            void* engine = ue_find_object("WillowGameEngine", "Transient.WillowGameEngine_0");
            if (engine) {
                Sleep(3000);
                self_test(engine);
                hook_test();
                g_call_test_done = CreateEventA(NULL, TRUE, FALSE, NULL);
                ue_add_hook(ue_find_object("Function", "WillowGame.WillowGameViewportClient:Tick"), UE_PROCESS_EVENT, NULL, call_test_tick, engine, "test.Calls");
                if (WaitForSingleObject(g_call_test_done, 10000) != WAIT_OBJECT_0) { ++g_fail; logf_("bl2/ue3: call test did not finish on the game thread"); }
                logf_("bl2/ue3: self-test with hooks %s (%d mismatch%s)", g_fail ? "FAILED" : "passed", g_fail, g_fail == 1 ? "" : "es");
                return 0;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) { logf_("bl2/ue3: read fault while the engine was starting (try %d)", tries); }
    }
    logf_("bl2/ue3: the engine object never appeared");
    return 0;
}

int par_bl2_live_wanted(const char* dir);     // par_bl2_live.c
void par_bl2_live_start(void);

void par_bl2_ue3_start(const char* dir)
{
    char exe[MAX_PATH], e[8];
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    const char* s = strrchr(exe, '\\');
    if (_stricmp(s ? s + 1 : exe, "Borderlands2.exe")) return;
    int test = GetEnvironmentVariableA("PXPAR_BL2_UE3", e, sizeof(e)) && e[0] == '1';
    int native = par_bl2_live_wanted(dir);
    if (!test && !native) return;
    if (!bl2_ue3_build_ok()) { logf_("bl2/ue3: not the Borderlands2.exe build this was measured on; native engine access stays off"); return; }
    logf_("bl2/ue3: build check passed (base %p)%s", (void*)g_base, test ? "; self-test starts once the engine exists" : "");
    // BL2 loads this DLL from its engine thread, the one that runs ProcessEvent, so no event is mid-call while the entries are patched.
    if (!bl2_ue3_install_hooks()) return;
    if (native) par_bl2_live_start();
    if (test) { HANDLE t = CreateThread(NULL, 0, self_test_thread, NULL, 0, NULL); if (t) CloseHandle(t); }
}
