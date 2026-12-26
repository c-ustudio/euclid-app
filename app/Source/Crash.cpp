#include "Crash.h"
#include <array>
#include <atomic>
#include <cstring>
#include <exception>

#if JUCE_ANDROID || JUCE_LINUX
 #include <signal.h>
 #include <unistd.h>
 #include <fcntl.h>
 #include <dlfcn.h>
 #include <link.h>
 #include <ucontext.h>
 #include <unwind.h>
 #define EUCLID_CRASH 1
#else
 #define EUCLID_CRASH 0
#endif

namespace crash {
namespace {
// everything the handler touches is set up beforehand: no allocation, no locks while the app goes down
char pendingPath_[1024] = { 0 };
char version_[48] = { 0 }, buildId_[48] = { 0 };
struct Crumb { double t = 0; char s[88] = { 0 }; };
std::array<Crumb, 40> crumbs_;
std::atomic<uint32_t> nCrumbs_{ 0 };
std::atomic<bool> inHandler_{ false };
juce::File dir_;

#if EUCLID_CRASH
struct sigaction old_[32];
uint8_t altStack_[96 * 1024];

void put(int fd, const char* s){ if (s) (void)!write(fd, s, strlen(s)); }
void hex(int fd, uintptr_t v){ char b[19] = "0x"; for (int i = 0; i < 16; i++){ const int d = (int)((v >> ((15 - i) * 4)) & 15); b[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10); } b[18] = 0; put(fd, b); }
void dec(int fd, long v){ char b[24]; int i = 23; b[i] = 0; bool neg = v < 0; unsigned long u = neg ? (unsigned long)-v : (unsigned long)v; do { b[--i] = (char)('0' + u % 10); u /= 10; } while (u && i > 1); if (neg) b[--i] = '-'; put(fd, b + i); }
// one place in the code: its offset in its library, and the library
void frame(int fd, int k, uintptr_t pc){
  put(fd, "#"); if (k < 10) put(fd, "0"); dec(fd, k); put(fd, " pc ");
  Dl_info di; if (pc && dladdr((void*)pc, &di) && di.dli_fbase){
    hex(fd, pc - (uintptr_t)di.dli_fbase); put(fd, "  "); const char* f = di.dli_fname ? strrchr(di.dli_fname, '/') : nullptr; put(fd, f ? f + 1 : di.dli_fname);
    if (di.dli_sname){ put(fd, " ("); put(fd, di.dli_sname); put(fd, ")"); }
  } else hex(fd, pc);
  put(fd, "\n");
}
struct Unw { uintptr_t pcs[48]; int n = 0; };
_Unwind_Reason_Code unwindOne(struct _Unwind_Context* c, void* arg){
  auto* u = static_cast<Unw*>(arg); const uintptr_t pc = _Unwind_GetIP(c);
  if (pc && u->n < 48) u->pcs[u->n++] = pc;
  return u->n < 48 ? _URC_NO_REASON : _URC_END_OF_STACK;
}
void crumbsOut(int fd){
  put(fd, "\nLast things done (oldest first):\n");
  const uint32_t n = nCrumbs_.load(); const uint32_t from = n > crumbs_.size() ? n - (uint32_t)crumbs_.size() : 0;
  const double last = n ? crumbs_[(n - 1) % crumbs_.size()].t : 0;
  for (uint32_t i = from; i < n; i++){ const Crumb& c = crumbs_[i % crumbs_.size()]; put(fd, "  -"); dec(fd, (long)((last - c.t) * 1000)); put(fd, " ms  "); put(fd, c.s); put(fd, "\n"); }
}
void header(int fd, const char* what){
  put(fd, "Euclid "); put(fd, version_); put(fd, " crashed: "); put(fd, what); put(fd, "\nbuild id "); put(fd, buildId_); put(fd, "\n");
}
void onSignal(int sig, siginfo_t* info, void* ucv){
  if (inHandler_.exchange(true)){ sigaction(sig, &old_[sig], nullptr); raise(sig); return; }   // a crash while writing the report: just go
  const int fd = open(pendingPath_, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0){
    const char* name = sig == SIGSEGV ? "SIGSEGV (bad memory access)" : sig == SIGBUS ? "SIGBUS" : sig == SIGFPE ? "SIGFPE (arithmetic)" : sig == SIGILL ? "SIGILL" : sig == SIGABRT ? "SIGABRT (aborted)" : "signal";
    header(fd, name);
    put(fd, "fault address "); hex(fd, (uintptr_t)(info ? info->si_addr : nullptr)); put(fd, "  code "); dec(fd, info ? info->si_code : 0); put(fd, "  thread "); dec(fd, (long)gettid()); put(fd, "\n");
    uintptr_t pc = 0, lr = 0, fp = 0;
    auto* uc = static_cast<ucontext_t*>(ucv);
   #if defined(__aarch64__)
    if (uc){ pc = (uintptr_t)uc->uc_mcontext.pc; lr = (uintptr_t)uc->uc_mcontext.regs[30]; fp = (uintptr_t)uc->uc_mcontext.regs[29]; }
   #elif defined(__x86_64__)
    if (uc){ pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP]; fp = (uintptr_t)uc->uc_mcontext.gregs[REG_RBP]; }
   #endif
    put(fd, "\nWhere (from the registers, then the frames):\n");
    int k = 0; frame(fd, k++, pc); if (lr) frame(fd, k++, lr);
    for (int i = 0; i < 40 && fp && (fp & 7) == 0; i++){   // the frame pointers, as far as they look sane
      const uintptr_t next = ((uintptr_t*)fp)[0], ret = ((uintptr_t*)fp)[1];
      if (!ret) break;
      frame(fd, k++, ret);
      if (next <= fp || next - fp > (1u << 20)) break;
      fp = next;
    }
    put(fd, "\nUnwound:\n");
    Unw u; _Unwind_Backtrace(unwindOne, &u);
    for (int i = 0; i < u.n; i++) frame(fd, i, u.pcs[i]);
    crumbsOut(fd);
    close(fd);
  }
  sigaction(sig, &old_[sig], nullptr);   // and down it goes, as it would have (the system logs it too)
  raise(sig);
}
void onTerminate(){
  const int fd = open(pendingPath_, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd >= 0){
    const char* what = "an exception nobody caught";
    try { if (auto e = std::current_exception()) std::rethrow_exception(e); } catch (const std::exception& e){ what = e.what(); } catch (...){}
    header(fd, "uncaught exception"); put(fd, "what: "); put(fd, what); put(fd, "\n\nUnwound:\n");
    Unw u; _Unwind_Backtrace(unwindOne, &u); for (int i = 0; i < u.n; i++) frame(fd, i, u.pcs[i]);
    crumbsOut(fd); close(fd);
  }
  inHandler_ = true; abort();
}
int findBuildId(struct dl_phdr_info* info, size_t, void* want){
  if ((void*)info->dlpi_addr != want) return 0;
  for (int i = 0; i < info->dlpi_phnum; i++){
    const auto& ph = info->dlpi_phdr[i]; if (ph.p_type != PT_NOTE) continue;
    const uint8_t* p = (const uint8_t*)(info->dlpi_addr + ph.p_vaddr); const uint8_t* end = p + ph.p_memsz;
    while (p + 12 <= end){
      const uint32_t nsz = *(const uint32_t*)p, dsz = *(const uint32_t*)(p + 4), type = *(const uint32_t*)(p + 8);
      const uint8_t* name = p + 12; const uint8_t* desc = name + ((nsz + 3) & ~3u);
      if (type == 3 && nsz == 4 && memcmp(name, "GNU", 3) == 0){ int o = 0; for (uint32_t k = 0; k < dsz && o < 46; k++){ static const char* H = "0123456789abcdef"; buildId_[o++] = H[desc[k] >> 4]; buildId_[o++] = H[desc[k] & 15]; } buildId_[o] = 0; return 1; }
      p = desc + ((dsz + 3) & ~3u);
    }
  }
  return 0;
}
#endif
}  // namespace

void install(const juce::File& dir, const juce::String& version){
  dir_ = dir; dir.createDirectory();
  const auto path = dir.getChildFile("pending.txt").getFullPathName().toStdString();
  strncpy(pendingPath_, path.c_str(), sizeof pendingPath_ - 1);
  strncpy(version_, version.toRawUTF8(), sizeof version_ - 1);
#if EUCLID_CRASH
  { Dl_info di; if (dladdr((void*)&install, &di)) dl_iterate_phdr(findBuildId, di.dli_fbase); }
  stack_t ss{}; ss.ss_sp = altStack_; ss.ss_size = sizeof altStack_; ss.ss_flags = 0; sigaltstack(&ss, nullptr);   // (a stack overflow still has room to write)
  struct sigaction sa{}; sa.sa_sigaction = onSignal; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask);
  for (int s : { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT }) sigaction(s, &sa, &old_[s]);
  std::set_terminate(onTerminate);
#endif
}
void crumb(const juce::String& what){
  const uint32_t k = nCrumbs_.load(std::memory_order_relaxed);
  Crumb& c = crumbs_[k % crumbs_.size()];
  c.t = juce::Time::getMillisecondCounterHiRes() / 1000; strncpy(c.s, what.toRawUTF8(), sizeof c.s - 1); c.s[sizeof c.s - 1] = 0;
  nCrumbs_.store(k + 1, std::memory_order_release);
}
juce::File takePending(){
  const auto p = dir_.getChildFile("pending.txt");
  if (!p.existsAsFile() || p.getSize() == 0) return {};
  const auto to = dir_.getChildFile("crash-" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".txt");
  if (!p.moveFileTo(to)) return {};
  auto all = reports(); for (int i = 0; i + 10 < all.size(); i++) all[i].deleteFile();   // the last ten kept
  return to;
}
juce::Array<juce::File> reports(){
  auto a = dir_.findChildFiles(juce::File::findFiles, false, "crash-*.txt");
  std::sort(a.begin(), a.end(), [](const juce::File& x, const juce::File& y){ return x.getFileName() < y.getFileName(); });
  return a;
}
juce::String buildId(){ return juce::String(buildId_); }

}  // namespace crash
