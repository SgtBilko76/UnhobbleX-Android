// par_bl2_ue3.h - native access to Borderlands 2's engine objects (par_bl2_ue3.c; docs/BL2_NATIVE_EFFECTS.md).  Game thread only unless noted.
#pragma once

typedef struct { void** data; int count, max; } UeArray;   // TArray; an FString is one of wchar_t

int bl2_ue3_build_ok(void);                 // the Steam Borderlands2.exe these offsets were measured on (any thread)
int bl2_ue3_install_hooks(void);

const char* ue_name_text(int index);                         // an FName index's text; NULL when out of range
int ue_find_name(const char* text);                         // an FName index by text; -1 when not in the name table
const char* ue_name(void* obj, char* buf, int cap);         // "Name" or "Name_N"
const char* ue_path(void* obj, char* buf, int cap);         // "Package.Group.Object"
void* ue_class(void* obj);
void* ue_outer(void* obj);
void* ue_outermost(void* obj);
int ue_is_a(void* obj, const char* class_name);             // obj's class or one of its superclasses
void* ue_find_object(const char* cls, const char* path);    // exact class name (NULL: any); NULL when not loaded
void* ue_find_class(const char* name);
UeArray* ue_objects(void);                                  // GObjects (entries may be NULL)
int ue_alive(void* obj);                                    // still in the object table at its index (a weak reference)
void* ue_find_prop(void* strct, const char* name);          // own or inherited
void* ue_find_func(void* cls, const char* name);            // own or inherited
int ue_prop_offset(void* prop);
int ue_prop_dim(void* prop);                                // ArrayDim: a fixed (inline) array's length, 1 for a single value
int ue_prop_size(void* prop);                               // ElementSize (an array's inner property: one element)
void* ue_prop_extra(void* prop);                            // a struct property's struct, an array's inner property, a bool's mask
void ue_dump_struct(void* strct, int depth);                 // development aid: the property layout into the log
#define UE_FIELD(obj, offset, T) (*(T*)((unsigned char*)(obj) + (offset)))

enum { UE_PROCESS_EVENT = 1, UE_CALL_FUNCTION = 2, UE_ARGS = 4 };   // UE_ARGS: a script call's callbacks get its arguments as a parameter block
typedef int (*ue_pre_fn)(void* obj, void* func, void* parms, void* result, void* ctx);   // nonzero: the original is not run
typedef void (*ue_post_fn)(void* obj, void* func, void* parms, void* result, void* ctx);
int ue_add_hook(void* func, int via, ue_pre_fn pre, ue_post_fn post, void* ctx, const char* name);   // any thread

int ue_params_size(void* func);
void* ue_param(void* func, unsigned char* parms, const char* name, void** prop_out);
void* ue_param_at(void* func, unsigned char* parms, int index);   // the index-th parameter, whatever its name; NULL past the last
void* ue_param_prop(void* func, int index);                      // its property
int ue_set_bool_param(void* func, unsigned char* parms, const char* name, int value);
void* ue_return_value(void* func, unsigned char* parms);
void ue_call(void* obj, void* func, unsigned char* parms);
void ue_call_hooked(void* obj, void* func, unsigned char* parms);   // through ProcessEvent's entry: hooks see it (test aids)
void* ue_construct(void* cls, void* outer, unsigned long long flags, void* tmpl);
unsigned long long* ue_flags(void* obj);
int ue_copy_authored(void* src, void* dst, char* bad, int cap); // editable plain values (copy_authored); 0: a property owning an allocation
int ue_array_assign(UeArray* a, const void* src, int n, int elem);   // as script assigns an array of plain elements
void ue_free(void* p);                                      // an engine allocation handed to us (a returned FString's data)
void* ue_alloc(unsigned size);                              // an engine allocation (an FString argument's data); NULL with an unknown allocator
