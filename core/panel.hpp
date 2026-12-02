#pragma once
#include "json.hpp"
#include <functional>
#include <map>
#include <optional>

namespace cvw {
class Panel {
    using Emit=std::function<void(std::string_view,O const&)>;
    O reference;
    Emit emit;
    U clock=0, samples=0, lastSample=0, nextInstance=0, nextRun=0, wireCursor=0;
    unsigned alive=0, sequence=0;
    bool output=false, serviceActive=false, fixture=false;
    std::string session;
    std::string dbcHash;
    std::string signalFault, serviceFault;
    std::map<std::string,O> instances;
    std::map<std::string,O> catalog;
    std::map<std::string,O> values;
    struct Run {
        std::string id, instance, check, state, step, result="NOT_RUN";
        U due=0, deadline=0, keepalive=0, vcu=0, startCursor=0;
        unsigned stepRevision=1;
        A evidence;
        O cleanup;
        bool active=true;
        unsigned vcuAlive=0;
    };
    std::optional<Run> run;
    std::map<std::string,O> history;
    std::map<std::string,std::pair<std::string,O>> starts, responses;
    void refresh();
    O verdict(Run const& r) const;
    void state(Run& r,std::string next,std::string step);
    void finish(Run& r,std::string result,std::string reason,bool cleanup);
    bool service(Run& r,unsigned command,unsigned mask=0,bool keepalive=false);
    O validate(O const& document) const;
    O check_list(O const& instance) const;
public:
    Panel(std::string sessionId,O document,Emit publisher);
    void tick(U t);
    void stop_all();
    O dispatch(std::string const& op,O const& a);
};
}
