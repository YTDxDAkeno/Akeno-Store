// Akeno Gaming Hub - the Java runtime's play side (see java_vm.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The start sequence follows the OpenJDK launcher (java.base/share/native/libjli/java.c): VM on
// a new thread, main class through sun.launcher.LauncherHelper.checkAndLoadMain (JAR mode reads
// the manifest's Main-Class, Add-Opens/Add-Exports, Enable-Native-Access, Launcher-Agent),
// static main(String[]), then DetachCurrentThread and DestroyJavaVM, which waits for every
// non-daemon thread. The hooks are those the PS5 port's own probe installs
// (ps5-java25-homebrew Development/java25/probe/startup.cpp:155-157).
#ifdef AKENO_WITH_JAVA
#include "play/java_vm.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/components.hpp"
#include "play/guard.hpp"
#include "play/play.hpp"

#include <jni.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <string_view>
#include <thread>
#include <unistd.h>
#ifndef AKENO_JAVA_EMBEDDED
#include <dlfcn.h>
#endif

#ifdef AKENO_JAVA_EMBEDDED
// native/tools/java.sh archive: HotSpot's and the JDK natives' static constructors are moved to
// .data.rel.ro.jvm_init_array.*; ps5-link (PS5_LINK_JVM=1) collects them between these bounds.
// They run once, when the first Java game starts, never while the hub starts.
using JvmInitializer = void (*)();
extern "C" JvmInitializer __jvm_init_array_start[], __jvm_init_array_end[];
extern "C" void akeno_jvm_set_home(const char *home); // java-lookup.py
#endif

namespace akeno::play
{

namespace
{

// ---- the game's output -------------------------------------------------------------------------

// fd 1 and 2 go into a pipe while the VM runs; a thread writes each line to <saves>/java.log and
// to Akeno's log. On the host Akeno's log is stderr itself, so lines go to the saved stderr.
class Pump
{
  public:
    bool start(const std::string &path)
    {
        std::lock_guard lock(mutex_);
        if (running_)
            return true;
        file_ = std::fopen(path.c_str(), "w");
        int fds[2];
        std::fflush(stdout);
        std::fflush(stderr);
        if (::pipe(fds) != 0)
            return false;
        saved_out_ = ::dup(1);
        saved_err_ = ::dup(2);
        ::dup2(fds[1], 1);
        ::dup2(fds[1], 2);
        ::close(fds[1]);
        read_fd_ = fds[0];
        running_ = true;
        reader_ = std::thread([this] { read_loop(); });
        return true;
    }

    void stop()
    {
        {
            std::lock_guard lock(mutex_);
            if (!running_)
                return;
            running_ = false;
            std::fflush(stdout);
            std::fflush(stderr);
            // Restoring 1 and 2 closes the pipe's last write end: the reader sees the end.
            ::dup2(saved_out_, 1);
            ::dup2(saved_err_, 2);
        }
        if (reader_.joinable())
            reader_.join();
        std::lock_guard lock(mutex_);
        ::close(read_fd_);
        ::close(saved_out_);
        ::close(saved_err_);
        saved_out_ = saved_err_ = read_fd_ = -1;
        if (file_)
            std::fclose(file_);
        file_ = nullptr;
    }

    // One line from the game ("java") or from HotSpot itself ("jvm").
    void emit(const char *source, std::string_view line)
    {
        std::lock_guard lock(mutex_);
        emit_locked(source, line);
    }

  private:
    void emit_locked(const char *source, std::string_view line)
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
            line.remove_suffix(1);
        if (file_)
        {
            std::fwrite(line.data(), 1, line.size(), file_);
            std::fputc('\n', file_);
            std::fflush(file_);
        }
        const std::string text = std::string("[") + source + "] " + std::string(line.substr(0, 480));
#ifdef AKENO_HOST
        const int fd = saved_err_ >= 0 ? saved_err_ : 2;
        const std::string out = text + "\n";
        if (::write(fd, out.data(), out.size()) < 0)
            return;
#else
        platform::log("%s", text.c_str());
#endif
    }

    void read_loop()
    {
        std::string pending;
        char buffer[4096];
        for (;;)
        {
            const ssize_t n = ::read(read_fd_, buffer, sizeof buffer);
            if (n <= 0)
                break;
            pending.append(buffer, static_cast<std::size_t>(n));
            std::size_t at;
            while ((at = pending.find('\n')) != std::string::npos)
            {
                emit("java", std::string_view(pending).substr(0, at));
                pending.erase(0, at + 1);
            }
            if (pending.size() > 8192)
            {
                emit("java", pending);
                pending.clear();
            }
        }
        if (!pending.empty())
            emit("java", pending);
    }

    std::mutex mutex_;
    std::thread reader_;
    FILE *file_ = nullptr;
    int saved_out_ = -1, saved_err_ = -1, read_fd_ = -1;
    bool running_ = false;
};

Pump pump;
std::mutex vm_text_mutex;
std::string vm_text; // HotSpot prints in pieces; complete lines are emitted
void (*exit_handler)(int) = nullptr;
void (*abort_handler)() = nullptr; // --- stability: the VM's abort() hook, see finish_abort
bool vm_created = false;

jint JNICALL vm_vfprintf(FILE *, const char *format, va_list args)
{
    char text[2048];
    const int length = std::vsnprintf(text, sizeof text, format, args);
    if (length <= 0)
        return length;
    std::lock_guard lock(vm_text_mutex);
    vm_text.append(text, std::min<std::size_t>(static_cast<std::size_t>(length), sizeof text - 1));
    std::size_t at;
    while ((at = vm_text.find('\n')) != std::string::npos)
    {
        pump.emit("jvm", std::string_view(vm_text).substr(0, at));
        vm_text.erase(0, at + 1);
    }
    return length;
}

void flush_vm_text()
{
    std::lock_guard lock(vm_text_mutex);
    if (!vm_text.empty())
        pump.emit("jvm", vm_text);
    vm_text.clear();
}

void JNICALL vm_exit(jint code)
{
    flush_vm_text();
    pump.emit("jvm", vm_created ? "System.exit(" + std::to_string(code) + ")"
                                : "Die JVM hat den Start abgebrochen (" + std::to_string(code) + ")");
    pump.stop();
    platform::log("[java] the VM ends the process with %d%s", static_cast<int>(code),
                  vm_created ? "" : " during start");
    if (exit_handler)
        exit_handler(static_cast<int>(code));
}

void JNICALL vm_abort()
{
    flush_vm_text();
    pump.emit("jvm", "abort()");
    pump.stop();
    platform::log("[java] the VM aborted");
    if (abort_handler)
        abort_handler(); // the console: back to the hub with a message instead of a crashed title
}

// ---- the VM thread -------------------------------------------------------------------------------

using CreateVm = jint(JNICALL *)(JavaVM **, void **, void *);

struct Task
{
    const java::Launch *plan = nullptr;
    CreateVm create = nullptr;
    int code = -1;
    std::string error;
};

bool describe_exception(JNIEnv *env)
{
    if (!env->ExceptionCheck())
        return false;
    env->ExceptionDescribe(); // prints to System.err, i.e. into the game's log
    env->ExceptionClear();
    return true;
}

jclass load_main_class(JNIEnv *env, const java::Launch &plan, std::string &error)
{
    // The launcher's way: LauncherHelper also applies the manifest's launcher attributes.
    if (jclass helper = env->FindClass("sun/launcher/LauncherHelper"))
    {
        const jmethodID check = env->GetStaticMethodID(helper, "checkAndLoadMain", "(ZILjava/lang/String;)Ljava/lang/Class;");
        if (check)
        {
            constexpr jint kClassMode = 1, kJarMode = 2; // LauncherHelper.LM_CLASS / LM_JAR
            const std::string what = plan.jar_mode ? plan.jar : plan.main_class;
            jstring name = env->NewStringUTF(what.c_str());
            auto main = static_cast<jclass>(
                env->CallStaticObjectMethod(helper, check, JNI_TRUE, plan.jar_mode ? kJarMode : kClassMode, name));
            env->DeleteLocalRef(name);
            env->DeleteLocalRef(helper);
            if (!describe_exception(env) && main)
                return main;
            error = "Die Hauptklasse " + plan.main_class + " lässt sich nicht laden (Details in java.log)";
            return nullptr;
        }
        env->DeleteLocalRef(helper);
    }
    describe_exception(env);
    // Without LauncherHelper (a reduced class library): the system class loader directly.
    std::string binary = plan.main_class;
    for (char &c : binary)
        if (c == '.')
            c = '/';
    jclass main = env->FindClass(binary.c_str());
    if (describe_exception(env) || !main)
    {
        error = "Die Hauptklasse " + plan.main_class + " fehlt";
        return nullptr;
    }
    return main;
}

int run_main(JNIEnv *env, const java::Launch &plan, std::string &error)
{
    jclass main = load_main_class(env, plan, error);
    if (!main)
        return -1;
    const jmethodID entry = env->GetStaticMethodID(main, "main", "([Ljava/lang/String;)V");
    if (describe_exception(env) || !entry)
    {
        error = plan.main_class + " hat kein \"public static void main(String[])\"";
        return -1;
    }
    jclass string = env->FindClass("java/lang/String");
    jobjectArray args = string ? env->NewObjectArray(static_cast<jsize>(plan.arguments.size()), string, nullptr) : nullptr;
    for (std::size_t i = 0; args && i < plan.arguments.size(); ++i)
    {
        jstring value = env->NewStringUTF(plan.arguments[i].c_str());
        env->SetObjectArrayElement(args, static_cast<jsize>(i), value);
        env->DeleteLocalRef(value);
    }
    if (describe_exception(env) || !args)
    {
        error = "Die Startargumente lassen sich nicht übergeben";
        return -1;
    }
    pump.emit("jvm", plan.main_class + ".main(" + std::to_string(plan.arguments.size()) + " arguments)");
    env->CallStaticVoidMethod(main, entry, args);
    // As the launcher: an exception out of main() is printed and the exit code is 1.
    const int code = describe_exception(env) ? 1 : 0;
    env->DeleteLocalRef(args);
    env->DeleteLocalRef(string);
    env->DeleteLocalRef(main);
    return code;
}

void *vm_thread(void *context)
{
    Task &task = *static_cast<Task *>(context);
    const java::Launch &plan = *task.plan;
    std::vector<JavaVMOption> options;
    for (const std::string &option : plan.options)
        options.push_back({const_cast<char *>(option.c_str()), nullptr});
    options.push_back({const_cast<char *>("vfprintf"), reinterpret_cast<void *>(&vm_vfprintf)});
    options.push_back({const_cast<char *>("exit"), reinterpret_cast<void *>(&vm_exit)});
    options.push_back({const_cast<char *>("abort"), reinterpret_cast<void *>(&vm_abort)});
    JavaVMInitArgs args{};
    args.version = JNI_VERSION_10;
    args.nOptions = static_cast<jint>(options.size());
    args.options = options.data();
    args.ignoreUnrecognized = JNI_FALSE;
    JavaVM *vm = nullptr;
    JNIEnv *env = nullptr;
    const jint created = task.create(&vm, reinterpret_cast<void **>(&env), &args);
    if (created != JNI_OK || !vm || !env)
    {
        task.error = "Die JVM ließ sich nicht starten (JNI_CreateJavaVM: " + std::to_string(created) + ")";
        return nullptr;
    }
    vm_created = true;
    task.code = run_main(env, plan, task.error);
    if (vm->DetachCurrentThread() != JNI_OK)
        pump.emit("jvm", "DetachCurrentThread failed");
    // Waits for the game's other non-daemon threads (its window and game loop often run there).
    vm->DestroyJavaVM();
    return nullptr;
}

} // namespace

void set_java_exit_handler(void (*handler)(int code)) { exit_handler = handler; }

int run_jvm(const java::Launch &plan, const std::string &libjvm, std::string &error)
{
    Task task;
    task.plan = &plan;
#ifdef AKENO_JAVA_EMBEDDED
    (void)libjvm;
    // Akeno patch 0001 (native/tools/java-patches): java.home and user.dir come from here
    // instead of the port's fixed /app0/assets/java25 and /app0.
    ::setenv("AKENO_JVM_HOME", plan.java_home.c_str(), 1);
    if (!plan.workdir.empty())
        ::setenv("AKENO_JVM_USER_DIR", plan.workdir.c_str(), 1);
    akeno_jvm_set_home(plan.java_home.c_str());
    static std::once_flag constructed;
    std::call_once(constructed, [] {
        int count = 0;
        for (JvmInitializer *fn = __jvm_init_array_start; fn != __jvm_init_array_end; ++fn)
            if (*fn)
                (*fn)(), ++count;
        platform::log("[java] %d JVM constructors run", count);
    });
    task.create = &JNI_CreateJavaVM;
#else
    // RTLD_GLOBAL as the launcher does (java_md.c LoadJavaVM): the JDK's own natives resolve
    // JVM_* symbols from it.
    void *library = ::dlopen(libjvm.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!library)
    {
        const char *why = ::dlerror();
        error = "Die JVM-Bibliothek lässt sich nicht laden: " + libjvm + (why ? std::string(" (") + why + ")" : "");
        return -1;
    }
    task.create = reinterpret_cast<CreateVm>(::dlsym(library, "JNI_CreateJavaVM"));
    if (!task.create)
    {
        error = "JNI_CreateJavaVM fehlt in " + libjvm;
        return -1;
    }
#endif
    char previous[4096];
    const bool had_cwd = ::getcwd(previous, sizeof previous) != nullptr;
    if (!plan.workdir.empty() && ::chdir(plan.workdir.c_str()) != 0)
    {
        error = "Der Arbeitsordner ist nicht erreichbar: " + plan.workdir;
        return -1;
    }
    for (const std::string &option : plan.options)
        if (starts_with(option, "-Djava.io.tmpdir="))
            fs::make_dirs(option.substr(17));
    fs::make_dirs(fs::parent(plan.log));
    // Akeno's own log goes to stderr on the host: log before stderr is redirected.
    platform::log("[java] VM %s, %zu options, class path %zu entries, %s", libjvm.empty() ? "embedded" : libjvm.c_str(),
                  plan.options.size(), plan.classpath.size(), plan.jar_mode ? "JAR mode" : "class mode");
    pump.start(plan.log);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 8u << 20);
    pthread_t thread;
    const int started = pthread_create(&thread, &attributes, &vm_thread, &task);
    pthread_attr_destroy(&attributes);
    if (started == 0)
        pthread_join(thread, nullptr);
    flush_vm_text();
    pump.stop();
    if (had_cwd && ::chdir(previous) != 0)
        platform::log("[java] could not return to %s", previous);
    if (started != 0)
    {
        error = "Der Java-Thread ließ sich nicht starten";
        return -1;
    }
    if (task.code < 0 && error.empty())
        error = task.error.empty() ? "Die JVM wurde mit einem Fehler beendet" : task.error;
    return task.code;
}

namespace
{

std::string game_id;
bool to_hub = false;

// System.exit(): leave as main() would after play::run returned (src/main.cpp).
void finish_play(int code)
{
    platform::log("[play] Java game %s ended with System.exit(%d)", game_id.c_str(), code);
    // A JVM that did not come up is a failed start for the guard; System.exit of a running game is not.
    if (vm_created)
        guard::mark_clean_exit(); // --- guard: this runtime ends the process itself (play/guard.hpp)
    if (!vm_created)
    {
        fs::make_dirs(fs::join(platform::data_dir(), "launch"));
        fs::write_atomic(fs::join(platform::data_dir(), "launch/play-error.txt"),
                         game_id + "\nDie JVM hat den Start abgebrochen (Details in java.log)\n");
    }
    if (to_hub || !vm_created)
        platform::restart({"--return=" + game_id});
    platform::quit();
}

// --- stability: HotSpot calls the "abort" hook right before abort(), which on the PS5 leaves a
// crashed title (no message, black screen). On the console Akeno says why and returns to the hub.
void finish_abort()
{
    if (!platform::is_console())
        return;
    fs::make_dirs(fs::join(platform::data_dir(), "launch"));
    fs::write_atomic(fs::join(platform::data_dir(), "launch/play-error.txt"),
                     game_id + "\nDie Java-VM ist abgestürzt (abort, Details in java.log)\n");
    platform::restart({"--return=" + game_id});
    platform::quit();
}
// --- end stability ---

} // namespace

int run_java(const GameProfile &profile, std::string &error)
{
    const bool console = platform::is_console();
    std::string home, libjvm;
#ifdef AKENO_HOST
    // Test path: the JDK of this PC.
    if (const char *forced = std::getenv("AKENO_JAVA_HOME"); forced && *forced)
        home = forced;
#ifdef AKENO_JAVA_HOME_DEFAULT
    if (home.empty())
        home = AKENO_JAVA_HOME_DEFAULT;
#endif
    libjvm = fs::join(home, "lib/server/libjvm.so");
#else
    const auto component = installed_component("jvm");
    if (!component)
    {
        error = "Die Java-Komponente fehlt; sie wird beim nächsten Start geladen";
        return -1;
    }
    home = component->path;
#ifndef AKENO_JAVA_EMBEDDED
    error = "Dieser Akeno-Build enthält keine eingebettete JVM (HotSpot des PS5-Ports)";
    return -1;
#endif
#endif
    java::Launch plan;
    if (!java::plan_launch(profile, home, console, plan, error))
        return -1;
    if (!plan.jar.empty())
        if (std::string blocker = java::play_blocker(java::inspect_jar(plan.jar), java::java_home_version(home), console);
            !blocker.empty())
        {
            error = blocker;
            return -1;
        }
    game_id = profile.id;
    to_hub = current_request().from_hub;
    set_java_exit_handler(&finish_play);
    abort_handler = &finish_abort; // --- stability
    const int code = run_jvm(plan, libjvm, error);
    platform::log("[play] Java ended with %d", code);
    return code;
}

} // namespace akeno::play
#endif
