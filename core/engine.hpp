#pragma once
#include "dbc.hpp"
#include <deque>
#include <functional>
#include <memory>
#include <set>

namespace cvw {
class Panel;
struct Frame {
    unsigned id;
    bridge::Bytes bytes;
};
struct Sender {
    O config;
    unsigned revision=1;
    U period, lateness;
};
struct Run {
    std::string id, sender, state="running";
    Sender active;
    U start, slot=0, accepted=0, pausedAt=0;
};
class Engine {
    std::string session;
    bool online=false, armed=false, busOff=false;
    U epoch=0, generation=0, sequence=0, cursor=0, attempts=0, runIds=0;
    U binding=0, rxWireSeq=0, rxSeen=0, wireSeq=0;
    U now=0;
    bridge::Parser incoming, bridgeInbound, peerIncoming;
    std::set<U> peerAttempts;
    std::deque<std::pair<U,O>> eventRing, frameRing;
    std::map<std::string,Dbc> databases;
    struct Binding {
        std::vector<std::string> hashes;
        std::map<unsigned,std::string> choices;
    };
    std::map<U,Binding> bindings;
    std::map<std::string,Sender> senders;
    std::map<std::string,Run> runs;
    std::map<std::string,O> tx;
    std::deque<std::string> txKeys;
    std::string fault;
    std::string deployment="draft";
    struct Pending { std::string id; Frame frame; U wireAttempt; };
    std::deque<Pending> pending;
    struct Dedup { std::string signature; O result; };
    std::map<std::string,Dedup> dedup;
    std::deque<std::string> dedupKeys;
    std::unique_ptr<Panel> panel;
    O caps() const;
    O status() const;
    void channel(O const& a) const;
    void permit(O const& a) const;
    O remember(std::string const& op,O const& a,std::function<O()> action);
    O rx(std::vector<Frame> const& frames, O const& options);
    O bridge_control(O const& request);
    void flush(std::string_view reason);
    void gap(std::string_view layer,std::string_view reason,U count);
    O make_frame(Frame const& frame,const char* direction,U tick,U measured,std::string_view attempt={});
    std::string new_tx(Frame const& frame,O const& extras);
    void transmit(std::string const& id,Frame const& frame,U wireAttempt);
    void evidence(std::string const& id,const char* state,O const& extras={});
    O decode_frame(Frame const& frame,U revision) const;
    std::vector<std::pair<Message const*,std::string const*>> definitions(unsigned id,U revision) const;
    Binding load_binding(O const& input) const;
    O binding_json(Binding const& mapping) const;
    O project_snapshot() const;
    O restore_project(O const& project);
    Message const& lookup(O const& frame) const;
    Frame build_frame(O const& spec,A const& generators,U elapsed,U accepted,bool validate=false) const;
    Sender sender_config(O const& config,unsigned revision) const;
    void run_state(Run& run,std::string_view state,std::string_view reason={});
    void schedule();
public:
    explicit Engine(std::string sessionId,O document);
    ~Engine();
    void tick(U t);
    O dispatch(std::string const& op,O const& a);
    O events(U after,unsigned limit,std::string const& topic,bool allowGap) const;
    void emit(std::string_view type,O const& data);
};
}
