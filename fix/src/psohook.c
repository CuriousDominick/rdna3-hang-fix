// psohook: a VERSION.dll proxy that watches D3D12 pipeline creation inside VIctory Bogdy.
// Test build: with PSOHOOK_MODE unset it changes nothing and only logs the pipeline settings of the two hanging pipelines
// (mesh 38ad582f523fd7cf / 8f690b0f5dbbce02) to psohook.log next to victory-amd.exe.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- version.dll forwarding
static HMODULE g_ver;
#define VER_FUNCS(X) \
  X(GetFileVersionInfoA) X(GetFileVersionInfoByHandle) X(GetFileVersionInfoExA) X(GetFileVersionInfoExW) \
  X(GetFileVersionInfoSizeA) X(GetFileVersionInfoSizeExA) X(GetFileVersionInfoSizeExW) X(GetFileVersionInfoSizeW) \
  X(GetFileVersionInfoW) X(VerFindFileA) X(VerFindFileW) X(VerInstallFileA) X(VerInstallFileW) \
  X(VerLanguageNameA) X(VerLanguageNameW) X(VerQueryValueA) X(VerQueryValueW)

#define DECL_PTR(n) void *p_##n;
VER_FUNCS(DECL_PTR)
#define STUB(n) __attribute__((naked)) void proxy_##n(void) { __asm__ volatile("jmp *%0" :: "m"(p_##n)); }
VER_FUNCS(STUB)

static void load_version(void) {
  wchar_t path[MAX_PATH];
  GetSystemDirectoryW(path, MAX_PATH);
  wcscat(path, L"\\version.dll");
  g_ver = LoadLibraryW(path);
#define RESOLVE(n) p_##n = (void *)GetProcAddress(g_ver, #n);
  VER_FUNCS(RESOLVE)
}

// ---------------------------------------------------------------- log
static CRITICAL_SECTION g_cs;
static FILE *g_log;
static void logf_(const char *fmt, ...) {
  if (!g_log) return;
  EnterCriticalSection(&g_cs);
  SYSTEMTIME t; GetLocalTime(&t);
  fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
  va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
  fputc('\n', g_log); fflush(g_log);
  LeaveCriticalSection(&g_cs);
}

// ---------------------------------------------------------------- targets
typedef struct { const char *name; uint8_t hash[16]; size_t size; } target_t;
static const target_t g_targets[] = {
  { "mesh 38ad582f523fd7cf", {0xdc,0x6c,0xc0,0x05,0x48,0x9b,0xd8,0x36,0xca,0xc7,0x13,0x0b,0xde,0xb7,0x88,0x94}, 14697 },
  { "mesh 8f690b0f5dbbce02", {0x0b,0xa9,0x7b,0x0a,0xc3,0xb9,0xf0,0xfd,0xf4,0x81,0x26,0x1e,0x39,0x23,0x26,0x9e}, 17020 },
  { "pixel d42a2d8a9d2c954a", {0x20,0x85,0xf9,0xbe,0x23,0x79,0x49,0xb0,0x5f,0xb5,0x0c,0xd4,0xca,0xb0,0xbe,0x60}, 11639 },
  { "pixel 271a87c54ac648a5", {0x1a,0x83,0xe5,0x04,0x79,0x0e,0x80,0x02,0x37,0x0a,0x74,0x9d,0x9e,0xca,0xc7,0xa6}, 17278 },
};
static const char *which(const void *code, size_t size) {
  if (!code || size < 20) return NULL;
  for (unsigned i = 0; i < sizeof g_targets / sizeof g_targets[0]; i++)
    if (memcmp((const uint8_t *)code + 4, g_targets[i].hash, 16) == 0) return g_targets[i].name;
  return NULL;
}
static const char *size_match(size_t size) {
  for (unsigned i = 0; i < sizeof g_targets / sizeof g_targets[0]; i++)
    if (g_targets[i].size == size) return g_targets[i].name;
  return NULL;
}

// ---------------------------------------------------------------- pipeline stream parsing
typedef struct { const void *code; size_t size; } bytecode_t;
typedef struct { size_t size; void *stream; } stream_desc_t;

static size_t inner_size(uint32_t type, int *align8) {
  *align8 = 0;
  switch (type) {
  case 0: *align8 = 1; return 8;                 // root signature
  case 1: case 2: case 3: case 4: case 5: case 6: case 24: case 25: *align8 = 1; return 16; // shaders
  case 7: *align8 = 1; return 32;                // stream output
  case 8: return 328;                            // blend
  case 9: return 4;                              // sample mask
  case 10: return 44;                            // rasterizer
  case 11: return 52;                            // depth stencil
  case 12: *align8 = 1; return 16;               // input layout
  case 13: return 4; case 14: return 4;
  case 15: return 36;                            // rt formats
  case 16: return 4; case 17: return 8; case 18: return 4;
  case 19: *align8 = 1; return 16;               // cached pso
  case 20: return 4;                             // flags
  case 21: return 56;                            // depth stencil1
  case 22: *align8 = 1; return 24;               // view instancing
  case 26: return 60;                            // depth stencil2
  case 27: return 44;                            // rasterizer1
  case 28: return 40;                            // rasterizer2
  }
  return 0;
}

static const char *type_name(uint32_t t) {
  static const char *n[] = {"ROOT_SIGNATURE","VS","PS","DS","HS","GS","CS","STREAM_OUTPUT","BLEND","SAMPLE_MASK",
    "RASTERIZER","DEPTH_STENCIL","INPUT_LAYOUT","IB_STRIP_CUT","PRIMITIVE_TOPOLOGY","RT_FORMATS","DS_FORMAT",
    "SAMPLE_DESC","NODE_MASK","CACHED_PSO","FLAGS","DEPTH_STENCIL1","VIEW_INSTANCING","?23","AS","MS",
    "DEPTH_STENCIL2","RASTERIZER1","RASTERIZER2"};
  return t < sizeof n / sizeof n[0] ? n[t] : "?";
}

// walks the stream; returns the name of a target shader found (mesh or pixel), or NULL
static const char *scan(const stream_desc_t *d, const char **ps_name, int *ms_size_hint) {
  const uint8_t *p = d->stream, *end = p + d->size;
  const char *hit = NULL;
  *ps_name = NULL; *ms_size_hint = 0;
  while (p + 4 <= end) {
    uint32_t type = *(const uint32_t *)p;
    int a8; size_t sz = inner_size(type, &a8);
    if (!sz) break;
    const uint8_t *inner = p + (a8 ? 8 : 4);
    if (type == 25 || type == 2) {
      const bytecode_t *bc = (const bytecode_t *)inner;
      const char *w = which(bc->code, bc->size);
      if (type == 25) { if (w) hit = w; else if (size_match(bc->size)) *ms_size_hint = (int)bc->size; }
      if (type == 2 && w) *ps_name = w;
    }
    size_t total = (a8 ? 8 : 4) + sz;
    total = (total + 7) & ~(size_t)7;
    p += total;
  }
  return hit;
}

static void dump(const char *how, const stream_desc_t *d, const char *hit, const char *ps) {
  logf_("=== %s: %s%s%s (stream %zu bytes)", how, hit, ps ? " + " : "", ps ? ps : "", d->size);
  const uint8_t *p = d->stream, *end = p + d->size;
  while (p + 4 <= end) {
    uint32_t type = *(const uint32_t *)p;
    int a8; size_t sz = inner_size(type, &a8);
    if (!sz) { logf_("  unknown subobject type %u, stop", type); break; }
    const uint8_t *in = p + (a8 ? 8 : 4);
    const uint32_t *u = (const uint32_t *)in;
    const float *f = (const float *)in;
    switch (type) {
    case 2: case 25: case 24: {
      const bytecode_t *bc = (const bytecode_t *)in;
      const uint8_t *h = (const uint8_t *)bc->code + 4;
      logf_("  %s size=%zu hash=%02x%02x%02x%02x%02x%02x%02x%02x... %s", type_name(type), bc->size,
            h[0],h[1],h[2],h[3],h[4],h[5],h[6],h[7], which(bc->code, bc->size) ? which(bc->code, bc->size) : "");
      break; }
    case 9: logf_("  SAMPLE_MASK 0x%08x", u[0]); break;
    case 10: case 27:
      logf_("  %s fill=%u cull=%u frontCCW=%u depthBias=%d/%g clamp=%g slope=%g depthClip=%u msaa=%u aaLine=%u forcedSampleCount=%u conservative=%u",
            type_name(type), u[0], u[1], u[2], (int)u[3], f[3], f[4], f[5], u[6], u[7], u[8], u[9], u[10]); break;
    case 28:
      logf_("  RASTERIZER2 fill=%u cull=%u frontCCW=%u depthBias=%g clamp=%g slope=%g depthClip=%u lineMode=%u forcedSampleCount=%u conservative=%u",
            u[0], u[1], u[2], f[3], f[4], f[5], u[6], u[7], u[8], u[9]); break;
    case 11: case 21:
      logf_("  %s depthEnable=%u writeMask=%u func=%u stencil=%u masks=%02x/%02x front=%u,%u,%u,%u back=%u,%u,%u,%u%s%u",
            type_name(type), u[0], u[1], u[2], u[3], in[16], in[17], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12],
            type == 21 ? " depthBounds=" : "", type == 21 ? u[13] : 0); break;
    case 26:
      logf_("  DEPTH_STENCIL2 depthEnable=%u writeMask=%u func=%u stencil=%u depthBounds=%u", u[0], u[1], u[2], u[3], u[14]); break;
    case 15: logf_("  RT_FORMATS n=%u fmt=%u,%u,%u,%u,%u,%u,%u,%u", u[8], u[0],u[1],u[2],u[3],u[4],u[5],u[6],u[7]); break;
    case 16: logf_("  DS_FORMAT %u", u[0]); break;
    case 17: logf_("  SAMPLE_DESC count=%u quality=%u", u[0], u[1]); break;
    case 20: logf_("  FLAGS 0x%x", u[0]); break;
    case 14: logf_("  PRIMITIVE_TOPOLOGY %u", u[0]); break;
    case 19: logf_("  CACHED_PSO size=%zu", ((const bytecode_t *)in)->size); break;
    case 8: logf_("  BLEND alphaToCoverage=%u independent=%u rt0: enable=%u logic=%u writeMask=%02x",
                  u[0], u[1], u[2], u[3], in[8 + 36]); break;
    default: logf_("  %s", type_name(type)); break;
    }
    size_t total = ((a8 ? 8 : 4) + sz + 7) & ~(size_t)7;
    p += total;
  }
}

// ---------------------------------------------------------------- test modes (PSOHOOK_MODE, comma separated)
static int m_stencil0, m_stencilw0, m_zwrite0, m_cons0, m_dump;
static void read_modes(void) {
  char buf[256] = {0};
  if (GetEnvironmentVariableA("PSOHOOK_MODE", buf, sizeof buf)) {
    m_stencil0 = strstr(buf, "stencil0") != NULL;
    m_stencilw0 = strstr(buf, "stencilw0") != NULL;
    m_zwrite0 = strstr(buf, "zwrite0") != NULL;
    m_cons0 = strstr(buf, "cons0") != NULL;
    m_dump = strstr(buf, "dump") != NULL;
  }
  logf_("modes: stencil0=%d stencilw0=%d zwrite0=%d cons0=%d dump=%d (PSOHOOK_MODE=\"%s\")",
        m_stencil0, m_stencilw0, m_zwrite0, m_cons0, m_dump, buf);
}
static wchar_t g_dir[MAX_PATH];

// returns a modified copy of the stream for target pipelines, or NULL to leave it alone
static stream_desc_t *modify(const stream_desc_t *d, stream_desc_t *out_desc) {
  if (!(m_stencil0 || m_stencilw0 || m_zwrite0 || m_cons0)) return NULL;
  uint8_t *copy = HeapAlloc(GetProcessHeap(), 0, d->size);
  if (!copy) return NULL;
  memcpy(copy, d->stream, d->size);
  uint8_t *p = copy, *end = copy + d->size;
  int changed = 0;
  while (p + 4 <= end) {
    uint32_t type = *(uint32_t *)p;
    int a8; size_t sz = inner_size(type, &a8);
    if (!sz) break;
    uint8_t *in = p + (a8 ? 8 : 4);
    uint32_t *u = (uint32_t *)in;
    if (type == 11 || type == 21) {            // depth stencil (0/1)
      if (m_zwrite0 && u[1]) { u[1] = 0; changed++; }
      if (m_stencil0 && u[3]) { u[3] = 0; changed++; }
      if (m_stencilw0 && in[17]) { in[17] = 0; changed++; }
    } else if (type == 26) {                   // depth stencil 2: no single write mask byte here
      if (m_zwrite0 && u[1]) { u[1] = 0; changed++; }
      if (m_stencil0 && u[3]) { u[3] = 0; changed++; }
    } else if (type == 10 || type == 27) {
      if (m_cons0 && u[10]) { u[10] = 0; changed++; }
    } else if (type == 28) {
      if (m_cons0 && u[9]) { u[9] = 0; changed++; }
    } else if (type == 19) {                   // cached pso no longer matches: drop it
      void **ptr = (void **)in; size_t *len = (size_t *)(in + 8);
      *ptr = NULL; *len = 0;
    }
    p += (((a8 ? 8 : 4) + sz + 7) & ~(size_t)7);
  }
  if (!changed) { HeapFree(GetProcessHeap(), 0, copy); return NULL; }
  out_desc->size = d->size; out_desc->stream = copy;
  return out_desc;
}

static void dump_ps(const stream_desc_t *d, const char *hit) {
  const uint8_t *p = d->stream, *end = p + d->size;
  while (p + 4 <= end) {
    uint32_t type = *(const uint32_t *)p;
    int a8; size_t sz = inner_size(type, &a8);
    if (!sz) break;
    if (type == 2) {
      const bytecode_t *bc = (const bytecode_t *)(p + 8);
      if (!which(bc->code, bc->size)) {           // a variant, not the plain translation
        const uint8_t *h = (const uint8_t *)bc->code + 4;
        wchar_t fn[MAX_PATH];
        swprintf(fn, MAX_PATH, L"%lspsohook-ps-%02x%02x%02x%02x%02x%02x%02x%02x-%lu.dxil", g_dir,
                 h[0],h[1],h[2],h[3],h[4],h[5],h[6],h[7], (unsigned long)bc->size);
        FILE *f = _wfopen(fn, L"wb");
        if (f) { fwrite(bc->code, 1, bc->size, f); fclose(f); logf_("dumped variant pixel shader of %s (%zu bytes)", hit, bc->size); }
      }
    }
    p += (((a8 ? 8 : 4) + sz + 7) & ~(size_t)7);
  }
}

// ---------------------------------------------------------------- hooks
typedef HRESULT (WINAPI *create_ps_t)(void *dev, const stream_desc_t *d, const GUID *riid, void **out);
typedef HRESULT (WINAPI *load_ps_t)(void *lib, const wchar_t *name, const stream_desc_t *d, const GUID *riid, void **out);
typedef HRESULT (WINAPI *create_lib_t)(void *dev, const void *blob, SIZE_T len, const GUID *riid, void **out);
typedef HRESULT (WINAPI *create_dev_t)(void *adapter, int level, const GUID *riid, void **out);

static create_ps_t real_create_ps;
static load_ps_t real_load_ps;
static create_lib_t real_create_lib;
static create_dev_t real_create_dev;
static volatile LONG g_seen, g_hits, g_dumped[8];

static const char *note(const char *how, const stream_desc_t *d) {
  InterlockedIncrement(&g_seen);
  const char *ps; int hint;
  const char *hit = scan(d, &ps, &hint);
  if (hit && m_dump) dump_ps(d, hit);
  if (hit) {
    LONG n = InterlockedIncrement(&g_hits);
    if (n <= 12) dump(how, d, hit, ps);
    else if (n % 50 == 0) logf_("(%ld matching pipelines so far)", n);
  } else if (hint) {
    static volatile LONG warned;
    if (InterlockedIncrement(&warned) <= 5) logf_("note: a mesh shader of size %d (a target's size) with a different hash", hint);
  }
  return hit;
}

static volatile LONG g_mods;
static HRESULT WINAPI hook_create_ps(void *dev, const stream_desc_t *d, const GUID *riid, void **out) {
  if (d && d->stream && note("CreatePipelineState", d)) {
    stream_desc_t md;
    if (modify(d, &md)) {
      HRESULT hr = real_create_ps(dev, &md, riid, out);
      LONG n = InterlockedIncrement(&g_mods);
      if (n <= 20 || FAILED(hr)) logf_("modified pipeline created -> 0x%08lx", (unsigned long)hr);
      HeapFree(GetProcessHeap(), 0, md.stream);
      if (SUCCEEDED(hr)) return hr;
      logf_("modified pipeline failed, falling back to the original");
    }
  }
  return real_create_ps(dev, d, riid, out);
}
static HRESULT WINAPI hook_load_ps(void *lib, const wchar_t *name, const stream_desc_t *d, const GUID *riid, void **out) {
  if (d && d->stream && note("PipelineLibrary::LoadPipeline", d) && (m_stencil0 || m_stencilw0 || m_zwrite0 || m_cons0)) {
    logf_("target pipeline asked from a library: refusing so it gets created (and modified) fresh");
    return E_INVALIDARG;
  }
  return real_load_ps(lib, name, d, riid, out);
}

static void *patch_slot(void *obj, int slot, void *fn) {
  void **vt = *(void ***)obj;
  void *old = vt[slot];
  if (old == fn) return NULL;
  DWORD prot;
  VirtualProtect(&vt[slot], sizeof(void *), PAGE_EXECUTE_READWRITE, &prot);
  vt[slot] = fn;
  VirtualProtect(&vt[slot], sizeof(void *), prot, &prot);
  return old;
}

static HRESULT WINAPI hook_create_lib(void *dev, const void *blob, SIZE_T len, const GUID *riid, void **out) {
  HRESULT hr = real_create_lib(dev, blob, len, riid, out);
  if (SUCCEEDED(hr) && out && *out && !real_load_ps) {
    void *old = patch_slot(*out, 13, (void *)hook_load_ps);   // ID3D12PipelineLibrary1::LoadPipeline
    if (old) { real_load_ps = (load_ps_t)old; logf_("hooked PipelineLibrary1::LoadPipeline"); }
  }
  return hr;
}

static HRESULT WINAPI hook_create_dev(void *adapter, int level, const GUID *riid, void **out);
#define hook_create_dev_entry hook_create_dev

// ---------------------------------------------------------------- inline hook on d3d12.dll!D3D12CreateDevice
// Used when the exe does not import D3D12CreateDevice (newer bogdy builds load d3d12.dll at runtime and look it
// up with GetProcAddress). The first 12 bytes of the export are replaced by "mov rax, hook; jmp rax".
// To call the original, the bytes are put back under a lock and the call is made. Once a device has been
// created and its vtable hooked, the export is left restored (later devices share the hooked vtable);
// until then the jump is put back after each call.
static CRITICAL_SECTION g_inl_cs;
static uint8_t *g_inl_target;
static uint8_t g_inl_orig[12];
static volatile int g_inl_on;

static void inl_write(const uint8_t *bytes) {
  DWORD prot;
  VirtualProtect(g_inl_target, sizeof g_inl_orig, PAGE_EXECUTE_READWRITE, &prot);
  memcpy(g_inl_target, bytes, sizeof g_inl_orig);
  VirtualProtect(g_inl_target, sizeof g_inl_orig, prot, &prot);
  FlushInstructionCache(GetCurrentProcess(), g_inl_target, sizeof g_inl_orig);
}
static void inl_jump_bytes(uint8_t *b, void *to) {
  b[0] = 0x48; b[1] = 0xB8;                      // mov rax, imm64
  memcpy(b + 2, &to, 8);
  b[10] = 0xFF; b[11] = 0xE0;                    // jmp rax
}

static HRESULT call_real_create_dev(void *adapter, int level, const GUID *riid, void **out) {
  if (!g_inl_on) return real_create_dev(adapter, level, riid, out);
  EnterCriticalSection(&g_inl_cs);
  inl_write(g_inl_orig);
  HRESULT hr = real_create_dev(adapter, level, riid, out);
  if (!(SUCCEEDED(hr) && out && *out)) {   // no device came back (a support probe with out == NULL, or a failure): re-arm
    uint8_t jmp[12];
    inl_jump_bytes(jmp, (void *)hook_create_dev_entry);
    inl_write(jmp);
  } else g_inl_on = 0;                     // hook_create_dev hooks this device's vtable next; later devices share it
  LeaveCriticalSection(&g_inl_cs);
  return hr;
}

static HRESULT WINAPI hook_create_dev(void *adapter, int level, const GUID *riid, void **out) {
  HRESULT hr = call_real_create_dev(adapter, level, riid, out);
  logf_("D3D12CreateDevice -> 0x%08lx", (unsigned long)hr);
  if (SUCCEEDED(hr) && out && *out && !real_create_ps) {
    void *o1 = patch_slot(*out, 47, (void *)hook_create_ps);  // ID3D12Device2::CreatePipelineState
    void *o2 = patch_slot(*out, 44, (void *)hook_create_lib); // ID3D12Device1::CreatePipelineLibrary
    if (o1) real_create_ps = (create_ps_t)o1;
    if (o2) real_create_lib = (create_lib_t)o2;
    logf_("hooked device: CreatePipelineState=%s CreatePipelineLibrary=%s", o1 ? "yes" : "no", o2 ? "yes" : "no");
  }
  return hr;
}

// patch the exe's import of d3d12.dll!D3D12CreateDevice (older bogdy builds)
static int patch_iat(void) {
  uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
  IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
  IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir.VirtualAddress) return 0;
  for (IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); imp->Name; imp++) {
    if (_stricmp((char *)(base + imp->Name), "d3d12.dll") != 0) continue;
    IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
    IMAGE_THUNK_DATA *funcs = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
    for (; names->u1.AddressOfData; names++, funcs++) {
      if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
      IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
      if (strcmp((char *)ibn->Name, "D3D12CreateDevice") != 0) continue;
      DWORD prot;
      VirtualProtect(&funcs->u1.Function, sizeof(void *), PAGE_READWRITE, &prot);
      real_create_dev = (create_dev_t)funcs->u1.Function;
      funcs->u1.Function = (ULONG_PTR)hook_create_dev;
      VirtualProtect(&funcs->u1.Function, sizeof(void *), prot, &prot);
      return 1;
    }
  }
  return 0;
}

// d3d12.dll was already loaded when psohook came in, so the game may have its device already: make a
// throwaway device through the hooked export (on a thread, never under the loader lock). Its vtable is the
// runtime's and is shared by every device in the process, the game's included.
static DWORD WINAPI late_device_thread(void *arg) {
  (void)arg;
  static const GUID iid_dev = {0x189819f1, 0x1db6, 0x4b57, {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};
  if (real_create_ps) return 0;                      // the game's own device got there first
  void *dev = NULL;
  HRESULT hr = ((create_dev_t)(void *)g_inl_target)(NULL, 0xb000 /* 11_0 */, &iid_dev, &dev);
  logf_("throwaway device for the vtable hook -> 0x%08lx", (unsigned long)hr);
  if (SUCCEEDED(hr) && dev) {
    typedef ULONG (WINAPI *release_t)(void *);
    ((release_t)(*(void ***)dev)[2])(dev);
  }
  return 0;
}

// nothing imports it: hook the export itself, so any way of getting to it (GetProcAddress included) lands here
static int hook_export(void) {
  int already = GetModuleHandleW(L"d3d12.dll") != NULL;
  HMODULE d3d = LoadLibraryW(L"d3d12.dll");          // the same search order the game uses
  if (!d3d) { logf_("d3d12.dll could not be loaded (%lu)", (unsigned long)GetLastError()); return 0; }
  uint8_t *fn = (uint8_t *)GetProcAddress(d3d, "D3D12CreateDevice");
  if (!fn) { logf_("d3d12.dll has no D3D12CreateDevice export"); return 0; }
  wchar_t dp[MAX_PATH]; GetModuleFileNameW(d3d, dp, MAX_PATH);
  InitializeCriticalSection(&g_inl_cs);
  g_inl_target = fn;
  memcpy(g_inl_orig, fn, sizeof g_inl_orig);
  real_create_dev = (create_dev_t)(void *)fn;
  g_inl_on = 1;
  uint8_t jmp[12];
  inl_jump_bytes(jmp, (void *)hook_create_dev);
  inl_write(jmp);
  logf_("D3D12CreateDevice hooked in %ls at %p (first bytes %02x %02x %02x %02x)", dp, (void *)fn,
        g_inl_orig[0], g_inl_orig[1], g_inl_orig[2], g_inl_orig[3]);
  if (already) {
    logf_("d3d12.dll was already loaded before psohook: hooking the device vtable with a throwaway device");
    CreateThread(NULL, 0, late_device_thread, NULL, 0, NULL);
  }
  return 1;
}

static DWORD WINAPI summary_thread(void *arg) {
  (void)arg;
  for (;;) {
    Sleep(30000);
    logf_("summary: %ld pipelines seen, %ld with a target mesh shader", g_seen, g_hits);
  }
  return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res) {
  (void)res;
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(inst);
    load_version();
    InitializeCriticalSection(&g_cs);
    wchar_t exe[MAX_PATH], logp[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    { wchar_t *b = wcsrchr(exe, L'\\'); if (!b || _wcsicmp(b + 1, L"victory-amd.exe") != 0) return TRUE; } // only inside bogdy's game process
    wcscpy(logp, exe);
    wchar_t *slash = wcsrchr(logp, L'\\');
    if (slash) { wcscpy(slash + 1, L"psohook.log"); wcsncpy(g_dir, logp, slash + 1 - logp); }
    g_log = _wfopen(logp, L"w");
    logf_("psohook loaded into %ls", exe);
    read_modes();
    if (patch_iat()) logf_("D3D12CreateDevice import found and hooked");
    else {
      logf_("D3D12CreateDevice is not imported (newer bogdy loads d3d12.dll at runtime): hooking d3d12.dll directly");
      if (!hook_export()) logf_("could not hook D3D12CreateDevice: the fix is NOT active");
    }
    CreateThread(NULL, 0, summary_thread, NULL, 0, NULL);
  }
  return TRUE;
}
