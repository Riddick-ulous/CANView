#include <Windows.h>
#include <sddl.h>
#include "engine.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>

namespace {
using namespace cvw;
using namespace std::chrono_literals;
constexpr DWORD maxMessage=1024*1024;
constexpr U ms=1000000;
struct Handle {
    HANDLE value;
    ~Handle() { if (value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    operator HANDLE() const { return value; }
};
std::wstring sid_text(PSID sid) {
    LPWSTR text=nullptr;
    if (!ConvertSidToStringSidW(sid,&text)) throw std::runtime_error("Cannot stringify SID");
    std::wstring out(text);
    LocalFree(text);
    return out;
}
std::pair<std::wstring,std::wstring> current_sids() {
    HANDLE h=nullptr;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&h)) throw std::runtime_error("Cannot open current user token");
    Handle token{h};
    DWORD size=0;
    GetTokenInformation(token,TokenUser,nullptr,0,&size);
    std::vector<uint8_t> bytes(size);
    if (!size || !GetTokenInformation(token,TokenUser,bytes.data(),size,&size))
        throw std::runtime_error("Cannot read current user token");
    auto user=sid_text(reinterpret_cast<TOKEN_USER*>(bytes.data())->User.Sid);
    DWORD isContainer=0, returned=0;
    if (!GetTokenInformation(token,TokenIsAppContainer,&isContainer,sizeof(isContainer),&returned))
        throw std::runtime_error("Cannot read token isolation");
    if (!isContainer) return {user,{}};
    size=0;
    GetTokenInformation(token,TokenAppContainerSid,nullptr,0,&size);
    bytes.resize(size);
    if (!size || !GetTokenInformation(token,TokenAppContainerSid,bytes.data(),size,&size))
        throw std::runtime_error("Cannot read AppContainer SID");
    return {user,sid_text(reinterpret_cast<TOKEN_APPCONTAINER_INFORMATION*>(bytes.data())->TokenAppContainer)};
}
bool receive(HANDLE h,void* data,DWORD length) {
    auto out=static_cast<char*>(data);
    for (DWORD read=0;length;length-=read,out+=read)
        if (!ReadFile(h,out,length,&read,nullptr) || !read) return false;
    return true;
}
bool send(HANDLE h,J const& record) {
    auto body=dump(record);
    if (body.size()>maxMessage) return false;
    DWORD length=DWORD(body.size()),written=0;
    return WriteFile(h,&length,sizeof(length),&written,nullptr) && written==sizeof(length) &&
        WriteFile(h,body.data(),length,&written,nullptr) && written==length;
}
O failure(J const& id,std::string_view code,std::string_view message,O const& details={}) {
    return obj({{"id",id},{"ok",val(false)},{"error",obj({{"code",val(code)},{"message",val(message)},
        {"details",details},{"retryable",val(code=="QueueFull")}})}});
}
struct Server {
    const bool manual;
    Engine engine;
    std::mutex mutex;
    std::atomic<bool> closing=false;
    std::atomic<unsigned> clients=0;
    U simTime=0;
    Server(bool manual,std::string session,O panel) : manual(manual),engine(std::move(session),panel) {}
    O advance(O const& a) {
        require(manual,"Clock is controlled by the live simulator timer");
        auto dt=integer(a,"ms"),step=integer(a,"stepMs",dt);
        require(dt>=0 && dt<=10000 && (dt==0 || (step>0 && (dt-1)/step<1000)),"Invalid simulator clock increment");
        if (!dt) engine.tick(simTime);
        for (auto elapsed=0;elapsed<dt;) {
            auto delta=std::min(step,dt-elapsed);
            simTime+=U(delta)*ms;
            elapsed+=delta;
            engine.tick(simTime);
        }
        return obj({{"nowNs",dec(simTime)}});
    }
    void stream(HANDLE h,std::string const& topic,U cursor) {
        auto lastSent=std::chrono::steady_clock::now();
        while (!closing) {
            O batch;
            {
                std::scoped_lock lock(mutex);
                batch=engine.events(cursor,128,topic,true);
            }
            cursor=uint_string(batch,"cursor");
            if (array(batch,"events").Size() || std::chrono::steady_clock::now()-lastSent>=200ms) {
                if (!send(h,batch)) return;
                lastSent=std::chrono::steady_clock::now();
            }
            DWORD available=0;
            if (!PeekNamedPipe(h,nullptr,0,nullptr,&available,nullptr) || available)
                return; // Closing or writing to the dedicated stream handle cancels the subscription.
            std::this_thread::sleep_for(10ms);
        }
    }
    void handle(HANDLE raw) {
        Handle h{raw};
        struct Count {
            std::atomic<unsigned>& clients;
            ~Count() { --clients; }
        } count{clients};
        winrt::init_apartment();
        bool ready=false;
        while (!closing) {
            DWORD length=0;
            if (!receive(h,&length,sizeof(length)) || !length || length>maxMessage) return;
            std::string body(length,'\0');
            if (!receive(h,body.data(),length)) return;
            J id=nil();
            O result;
            std::string topic;
            U cursor=0;
            bool shutdown=false;
            try {
                auto request=parse(body);
                id=get(request,"id");
                require(id.ValueType()==JsonValueType::String && !narrow(id.GetString()).empty(),"Request ID must be a nonempty string");
                auto op=str(request,"op");
                auto a=object(request,"args");
                if (!ready || op=="hello") {
                    require(op=="hello" && integer(a,"version")==1,"Named Pipe API v1 hello required","UnsupportedVersion");
                    result=obj({{"version",val(1)},{"serverPid",val(GetCurrentProcessId())},{"simulated",val(true)},
                        {"manualClock",val(manual)},{"maxMessageBytes",val(maxMessage)}});
                    ready=true;
                } else if (op=="events.subscribe") {
                    topic=str(a,"topic","all"); cursor=uint_string(a,"afterCursor");
                    require(topic=="all" || topic=="checks.events" || topic=="signals","Unknown stream topic");
                    result=obj({{"topic",val(topic)},{"cursor",dec(cursor)}});
                } else {
                    std::scoped_lock lock(mutex);
                    if (op=="sim.advance") result=advance(a);
                    else if (op=="core.shutdown") {
                        result=engine.dispatch("senders.stopAll",O{});
                        shutdown=true;
                    } else result=engine.dispatch(op,a);
                }
                if (!send(h,obj({{"id",id},{"ok",val(true)},{"result",result}}))) return;
            } catch (Error const& e) {
                if (!send(h,failure(id,e.code,e.what(),e.details))) return;
                continue;
            } catch (winrt::hresult_error const& e) {
                if (!send(h,failure(id,"InvalidArgument",narrow(e.message())))) return;
                continue;
            } catch (std::exception const& e) {
                if (!send(h,failure(id,"InvalidArgument",e.what()))) return;
                continue;
            }
            if (shutdown) { FlushFileBuffers(h); closing=true; return; }
            if (!topic.empty()) { stream(h,topic,cursor); return; }
        }
    }
};
}
int wmain(int argc,wchar_t** argv) {
    try {
        bool manual=false,nameOnly=false;
        std::wstring suffix;
        std::filesystem::path document=L"Dokumentation/bms-master.panel.json";
        for (int i=1;i<argc;++i) {
            std::wstring_view arg=argv[i];
            if (arg==L"--manual-clock") manual=true;
            else if (arg==L"--pipe-name") nameOnly=true;
            else if (arg==L"--instance" && i+1<argc) suffix=argv[++i];
            else if (arg==L"--panel" && i+1<argc) document=argv[++i];
            else throw std::runtime_error("Unknown core argument");
        }
        if (suffix.size()>32 || suffix.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-")!=suffix.npos)
            throw std::runtime_error("Invalid instance suffix");
        auto [sid,package]=current_sids();
        std::wstring base=package.empty()?LR"(\\.\pipe\)":LR"(\\.\pipe\LOCAL\)";
        auto name=base+L"CanTool-v1-"+sid+(suffix.empty()?L"":L"-"+suffix);
        if (nameOnly) { std::wcout<<name<<std::endl; return 0; }
        winrt::init_apartment();
        std::ifstream file(document,std::ios::binary);
        if (!file) throw std::runtime_error("Missing panel document: "+document.string());
        std::string fileText{std::istreambuf_iterator<char>(file),{}};
        auto doc=parse(fileText);
        auto session="v"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64());
        auto* server=new Server(manual,std::move(session),doc); // pipe handlers live until process exit
        PSECURITY_DESCRIPTOR descriptor=nullptr;
        auto sddl=L"D:P(A;;GA;;;"+sid+L")";
        if (!package.empty()) sddl+=L"(A;;GA;;;"+package+L")S:(ML;;NW;;;LW)";
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&descriptor,nullptr))
            throw std::runtime_error("Cannot install per-user pipe ACL");
        SECURITY_ATTRIBUTES security{sizeof(security),descriptor,FALSE};
        std::thread timer([server]{
            winrt::init_apartment();
            auto origin=std::chrono::steady_clock::now();
            while (!server->closing) {
                if (!server->manual) {
                    auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-origin);
                    std::scoped_lock lock(server->mutex);
                    server->engine.tick(U(elapsed.count())*ms);
                }
                std::this_thread::sleep_for(1ms);
            }
        });
        timer.detach();
        bool first=true;
        while (!server->closing) {
            auto pipe=CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|(first?FILE_FLAG_FIRST_PIPE_INSTANCE:0),
                PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,
                PIPE_UNLIMITED_INSTANCES,64*1024,64*1024,0,&security);
            if (pipe==INVALID_HANDLE_VALUE) throw std::runtime_error("CreateNamedPipe failed: "+std::to_string(GetLastError()));
            first=false;
            bool attached=false;
            while (!server->closing) {
                if (ConnectNamedPipe(pipe,nullptr) || GetLastError()==ERROR_PIPE_CONNECTED) { attached=true; break; }
                auto error=GetLastError();
                if (error!=ERROR_PIPE_LISTENING && error!=ERROR_NO_DATA)
                    break;
                if (error==ERROR_NO_DATA) DisconnectNamedPipe(pipe);
                std::this_thread::sleep_for(2ms);
            }
            if (attached && server->clients<16) {
                DWORD mode=PIPE_READMODE_BYTE|PIPE_WAIT;
                if (SetNamedPipeHandleState(pipe,&mode,nullptr,nullptr)) {
                    ++server->clients;
                    std::thread([server,pipe]{server->handle(pipe);}).detach();
                    continue;
                }
            }
            CloseHandle(pipe);
        }
        LocalFree(descriptor);
    } catch (winrt::hresult_error const& e) {
        std::cerr<<winrt::to_string(e.message())<<'\n';
        return 1;
    } catch (std::exception const& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
