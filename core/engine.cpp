#include "engine.hpp"
#include "panel.hpp"
#include <algorithm>
#include <bit>
#include <memory>
#include <numbers>

namespace cvw {
namespace {
constexpr auto key="dicv3:can0";
constexpr U ms=1000000;
constexpr size_t historyLimit=8192;
constexpr size_t queueLimit=32;
Frame raw_frame(O const& f) {
    auto id=integer(f,"id",-1);
    auto dlc=integer(f,"dlc",-1);
    require(str(f,"idFormat","standard")=="standard" && str(f,"frameFormat","classical")=="classical" &&
        str(f,"kind","data")=="data" && !boolean(f,"brs") && !boolean(f,"esi"),
        "DICV3 simulator supports Classical standard data frames","UnsupportedCapability");
    require(id>=0 && id<=0x7ff && dlc>=0 && dlc<=8,"Invalid Classical ID or DLC");
    auto bytes=bridge::unhex(str(f,"dataHex"),8);
    require(bytes.size()==size_t(dlc),"DLC differs from payload","InvalidLength");
    return {unsigned(id),std::move(bytes)};
}
O raw_json(Frame const& f) {
    return obj({{"id",val(f.id)},{"dlc",val(f.bytes.size())},{"dataHex",val(bridge::hex(f.bytes))},
        {"idFormat",val("standard")},{"frameFormat",val("classical")},{"kind",val("data")},
        {"payload",val(bridge::hex(f.bytes))},{"brs",val(false)},{"esi",val(false)}});
}
double fraction(double p) { return p-std::floor(p); }
double exact_integer(O const& g,const char* name,double fallback=0) {
    auto x=num(g,name,fallback);
    require(x==std::trunc(x) && std::abs(x)<=9007199254740991.0,"Expected safe integer generator parameter");
    return x;
}
double generator(O const& g,U elapsed,U accepted) {
    auto type=str(g,"type");
    double t=double(elapsed)/1e9;
    auto phase=num(g,"phaseCycles");
    if (type=="constant") return num(g,"value");
    if (type=="sine" || type=="square") {
        auto hz=num(g,"frequencyHz");
        require(hz>0 && std::isfinite(hz*t+phase),"Invalid frequency or phase");
        auto p=fraction(hz*t+phase);
        if (type=="sine") {
            auto amplitude=num(g,"amplitude");
            require(amplitude>=0,"Negative sine amplitude");
            return num(g,"offset")+amplitude*std::sin(2*std::numbers::pi*p);
        }
        auto duty=num(g,"dutyCycle",0.5);
        auto low=num(g,"low"), high=num(g,"high");
        require(duty>=0 && duty<=1 && low<=high,"Invalid square levels or duty");
        return p<duty ? high : low;
    }
    if (type=="ramp") {
        auto length=num(g,"durationMs")/1000;
        auto mode=str(g,"mode","once");
        require(length>0,"Invalid ramp duration");
        require(mode=="repeat" || mode=="triangle" || (mode=="once" && phase==0),"Invalid ramp mode or phase");
        auto p=mode=="once" ? std::min(t/length,1.0) :
            mode=="triangle" ? 1-std::abs(2*fraction(t/(2*length)+phase)-1) : fraction(t/length+phase);
        return std::lerp(num(g,"start"),num(g,"end"),p);
    }
    require(type=="counter","Unknown generator");
    auto min=exact_integer(g,"min"),max=exact_integer(g,"max");
    auto initial=exact_integer(g,"initial"),step=exact_integer(g,"step",1);
    auto mode=str(g,"tick","accepted"),overflow=str(g,"overflow","wrap");
    require(max>=min && initial>=min && initial<=max,"Invalid counter range");
    require(mode=="time" || mode=="accepted","Invalid counter tick");
    require(overflow=="wrap" || overflow=="saturate" || overflow=="error","Invalid counter overflow");
    U n=accepted;
    if (mode=="time") {
        auto tick=integer(g,"tickMs");
        require(tick>0,"Invalid counter tickMs");
        n=elapsed/(U(tick)*ms);
    }
    if (overflow=="wrap") {
        // Modular multiplication keeps counter state exact across missed slots.
        auto modulus=U(int64_t(max)-int64_t(min))+1;
        auto signedStep=int64_t(step)%int64_t(modulus);
        U add=U(signedStep<0 ? signedStep+int64_t(modulus) : signedStep);
        U value=U(int64_t(initial)-int64_t(min));
        for (;n;n>>=1,add=(add+add)%modulus) if (n&1) value=(value+add)%modulus;
        return double(int64_t(min)+int64_t(value));
    }
    if (step==0) return initial;
    U available=U(step>0 ? int64_t(max)-int64_t(initial) : int64_t(initial)-int64_t(min));
    if (n>available/U(std::abs(step))) {
        require(overflow=="saturate","Counter overflow","OutOfRange");
        return step>0 ? max : min;
    }
    return double(int64_t(initial)+int64_t(n)*int64_t(step));
}
O error_quality(const char* quality) {
    return obj({{"quality",val(quality)},{"signals",obj()}});
}
}
Engine::Engine(std::string id,O document) : session(std::move(id)) {
    bindings.emplace(0,Binding{});
    panel=std::make_unique<Panel>(session+"-bms",document,[this](auto type,auto o){emit(type,o);});
}
Engine::~Engine()=default;
void Engine::emit(std::string_view type,O const& data) {
    auto e=obj({{"type",val(type)},{"cursor",dec(++cursor)},{"timeNs",dec(now)},{"simulated",val(true)},{"data",data}});
    eventRing.emplace_back(cursor,e);
    if (eventRing.size()>historyLimit) eventRing.pop_front();
}
void Engine::gap(std::string_view layer,std::string_view reason,U count) {
    emit("Gap",obj({{"layer",val(layer)},{"reason",val(reason)},{"count",dec(count)},
        {"channelKey",val(key)},{"channelEpoch",dec(epoch)},{"measurementNs",dec(now)}}));
}
O Engine::events(U after,unsigned limit,std::string const& topic,bool allowGap) const {
    A a;
    if (!eventRing.empty() && after<eventRing.front().first-1) {
        auto oldest=eventRing.front().first;
        if (!allowGap) throw Error("HistoryExpired","Event cursor outside ring",obj({{"oldestCursor",dec(oldest)}}));
        a.Append(obj({{"type",val("Gap")},{"cursor",dec(oldest-1)},{"timeNs",dec(now)},{"simulated",val(true)},
            {"data",obj({{"layer",val("subscriber")},{"reason",val("HistoryExpired")},{"count",dec(oldest-after-1)}})}}));
        after=oldest-1;
    }
    for (auto const& [seq,e]:eventRing) {
        if (seq<=after) continue;
        if (a.Size()>=limit) break;
        after=seq;
        auto type=str(e,"type");
        if (topic=="all" || (topic=="checks.events" && (type.starts_with("Check") || type=="ServiceEvidence")) ||
            (topic=="signals" && (type=="SignalBatch" || type=="Gap"))) a.Append(e);
    }
    return obj({{"topic",val(topic)},{"cursor",dec(after)},{"events",a},{"nowNs",dec(now)}});
}
O Engine::caps() const {
    return obj({{"channelKey",val(key)},{"providerId",val("virtual-dicv3")},{"deviceId",val("dicv3-virtual")},
        {"portId",val("can0")},{"identityQuality",val("simulation")},{"simulated",val(true)},
        {"frameFormats",arr({val("classical")})},{"idFormats",arr({val("standard")})},
        {"nominalBitrateProfiles",arr({val(1000000)})},{"rx",val(true)},{"tx",val(true)},
        {"listenOnly",val(false)},{"access",val("exclusive")},{"scheduleModes",arr({val("device")})},
        {"profileState",val("simulated")},{"minimumPeriodMs",val(1)},{"transport",val("virtual-canb")},
        {"firmware",val("virtual-bridge-v1")},{"bootId",val(session)},{"unavailable",obj({
            {"canFd",val("DICV3 Classical profile")},{"hardware",val("Phase 1 virtual adapter")}})}});
}
O Engine::status() const {
    return obj({{"channelKey",val(key)},{"channelEpoch",dec(epoch)},{"armedGeneration",dec(generation)},
        {"state",val(busOff?"faulted":online?"online":"available")},{"busState",val(busOff?"busOff":online?"active":"unknown")},
        {"armed",val(armed)},{"sessionId",val(session)},{"profileState",val("simulated")},
        {"nominalBitrate",val(1000000)},{"frameFormat",val("classical")},{"schedulingMode",val("device")},{"mode",val("normal")},
        {"nowNs",dec(now)},{"simulated",val(true)}});
}
void Engine::channel(O const& a) const {
    require(str(a,"channelKey",key)==key,"Unknown DICV3 channel");
}
void Engine::permit(O const& a) const {
    channel(a);
    require(uint_string(a,"channelEpoch")==epoch,"Channel epoch changed","StaleEpoch");
    require(!busOff,"Virtual bus off","BusOff");
    require(online,"Channel closed","Disconnected");
    require(armed && uint_string(a,"armedGeneration")==generation,"Arm current channel generation","NeedsArm");
}
O Engine::remember(std::string const& op,O const& a,std::function<O()> action) {
    auto keyValue=str(a,"clientKey");
    require(!keyValue.empty() && keyValue.size()<=128,"A stable clientKey is required");
    auto k=op+":"+keyValue;
    auto content=signature(a);
    if (auto found=dedup.find(k);found!=dedup.end()) {
        require(found->second.signature==content,"clientKey already used for a different request");
        return found->second.result;
    }
    auto result=action();
    dedup.emplace(k,Dedup{content,result});
    dedupKeys.push_back(k);
    if (dedupKeys.size()>1024) { dedup.erase(dedupKeys.front()); dedupKeys.pop_front(); }
    return result;
}
std::vector<std::pair<Message const*,std::string const*>> Engine::definitions(unsigned id,U rev) const {
    auto const& mapping=bindings.at(rev);
    auto selection=mapping.choices.find(id);
    std::vector<std::pair<Message const*,std::string const*>> candidates;
    for (auto const& h:mapping.hashes) {
        if (selection!=mapping.choices.end() && h!=selection->second) continue;
        for (auto const& m:databases.at(h).messages)
            if (m.id==id && !m.extended && !m.fd) candidates.emplace_back(&m,&h);
    }
    return candidates;
}
O Engine::decode_frame(Frame const& f,U rev) const {
    auto candidates=definitions(f.id,rev);
    if (candidates.empty()) return error_quality("unbound");
    if (candidates.size()>1) return error_quality("ambiguous");
    auto [match,hash]=candidates.front();
    auto out=decode(*match,f.bytes);
    put(out,"dbcHash",val(*hash));
    return out;
}
O Engine::make_frame(Frame const& f,const char* direction,U tick,U measured,std::string_view attempt) {
    auto seq=++sequence;
    auto frame=raw_json(f);
    put(frame,"channelKey",val(key)); put(frame,"sessionId",val(session)); put(frame,"seq",dec(seq));
    put(frame,"direction",val(direction)); put(frame,"channelEpoch",dec(epoch)); put(frame,"bindingRevision",dec(binding));
    put(frame,"flags",arr({val("simulated")}));
    if (!attempt.empty()) put(frame,"attemptId",val(attempt));
    put(frame,"stamp",obj({{"hostIngressNs",dec(now)},{"measurementNs",dec(measured)},{"clockDomain",val("virtual-dicv3")},
        {"origin",val("virtualBus")},{"resolutionNs",dec(1000)},{"nativeTicks",dec(tick)},{"mappingQuality",val("exactSimulation")}}));
    auto decoded=decode_frame(f,binding);
    put(decoded,"bindingRevision",dec(binding));
    put(decoded,"frameRef",obj({{"sessionId",val(session)},{"seq",dec(seq)}}));
    put(frame,"decode",decoded);
    frameRing.emplace_back(seq,frame);
    if (frameRing.size()>historyLimit) frameRing.pop_front();
    emit("Frame",frame);
    return frame;
}
O Engine::bridge_control(O const& request) {
    auto data=dump(request);
    auto payload=bridge::Bytes(data.begin(),data.end());
    auto outbound=bridge::encode({1,1,std::move(payload)});
    auto packets=bridgeInbound.feed(outbound);
    require(packets.size()==1,"Bridge control packet rejected","BridgeProtocolError");
    auto const& bytes=packets.front().payload;
    auto decoded=parse(std::string(bytes.begin(),bytes.end()));
    auto type=str(decoded,"type");
    O reply;
    if (type=="hello" && integer(decoded,"version")==1) {
        reply=obj({{"type",val("welcome")},{"version",val(1)},{"nonce",get(decoded,"nonce")},
            {"deviceId",val("dicv3-virtual")},{"bootId",val(session)},{"features",arr({val("rxBatch"),val("txResult"),val("deviceSchedule")})},
            {"maxRxBatch",val(32)},{"timestamp",obj({{"widthBits",val(32)},{"tickHz",val(1000000)}})}});
    } else if (type=="open" && uint_string(decoded,"channelEpoch")==epoch+1) {
        reply=obj({{"type",val("opened")},{"channelEpoch",get(decoded,"channelEpoch")},
            {"sessionToken",val(session+"-"+std::to_string(epoch+1))},{"portId",val("can0")}});
    } else throw Error("BridgeProtocolError","Unexpected bridge control request");
    put(reply,"requestId",get(decoded,"requestId"));
    data=dump(reply);
    auto response=bridge::encode({4,1,bridge::Bytes(data.begin(),data.end())});
    packets=incoming.feed(response);
    require(packets.size()==1,"Bridge control response rejected","BridgeProtocolError");
    auto const& responseBytes=packets.front().payload;
    auto result=parse(std::string(responseBytes.begin(),responseBytes.end()));
    require(str(result,"requestId")==str(request,"requestId"),"Bridge request correlation failed","BridgeProtocolError");
    return result;
}
O Engine::rx(std::vector<Frame> const& frames,O const& a) {
    require(online && !busOff,"Channel unavailable","Disconnected");
    require(!frames.empty() && frames.size()<=32,"Virtual batch must contain 1 to 32 frames");
    auto frEpoch=uint_string(a,"channelEpoch",epoch);
    auto measured=uint_string(a,"measurementNs",now);
    require(measured<=now && now-measured<0x100000000ULL*1000,"RX timestamp outside supported wrap horizon");
    auto drops=integer(a,"drops",0);
    auto fragment=integer(a,"fragmentBytes",4096);
    require(fragment>0 && drops>=0,"Invalid fragment size or loss count");
    auto repeated=boolean(a,"duplicate"),badCrc=boolean(a,"badCrc");
    require(!repeated || (frEpoch==epoch && rxWireSeq>=frames.size() && drops==0),"No previous RX sequence to duplicate");
    auto seq=frEpoch!=epoch ? 1 : repeated ? rxWireSeq-frames.size()+1 : rxWireSeq+unsigned(drops)+1;
    if (frEpoch==epoch && !repeated) rxWireSeq=seq+frames.size()-1;
    auto tick=uint32_t(measured/1000);
    bridge::Batch data{frEpoch,seq,{}};
    for (auto const& f:frames) data.records.push_back({tick,f.id,f.bytes});
    auto bytes=bridge::encode({2,++wireSeq,bridge::encode_rx(data)});
    if (badCrc) bytes.back()^=1;
    auto errors=incoming.errors;
    U delivered=0;
    for (size_t i=0;i<bytes.size();i+=size_t(fragment)) {
        auto parts=std::span(bytes).subspan(i,std::min(size_t(fragment),bytes.size()-i));
        for (auto const& packet:incoming.feed(parts)) {
            auto batch=bridge::decode_rx(packet);
            if (batch.epoch!=epoch) continue;
            auto index=batch.first;
            for (auto const& record:batch.records) {
                if (index>rxSeen) {
                    if (index!=rxSeen+1) gap("bridgeRx","SequenceGap",index-rxSeen-1);
                    rxSeen=index;
                    auto hostTick=now/1000;
                    auto age=uint32_t(hostTick)-record.tick;
                    auto mapped=(hostTick-age)*1000;
                    make_frame({record.id,record.data},"rx",record.tick,mapped);
                    ++delivered;
                }
                ++index;
            }
        }
    }
    if (incoming.errors!=errors) gap("bridgeProtocol","MalformedFrame",1);
    return obj({{"delivered",val(delivered)},{"bridgeHex",val(bridge::hex(bytes))}});
}
std::string Engine::new_tx(Frame const& f,O const& extras) {
    auto id="a"+std::to_string(++attempts);
    auto record=obj({{"attemptId",val(id)},{"channelEpoch",dec(epoch)},{"status",val("queued")},
        {"evidence",arr()},{"frame",raw_json(f)},{"deadlineNs",dec(now)},{"deadlineClockDomain",val("virtual-dicv3")},
        {"configRevision",val(0)},{"simulated",val(true)}});
    for (auto const& entry:extras) record.Insert(entry.Key(),entry.Value());
    tx.emplace(id,record);
    txKeys.push_back(id);
    if (txKeys.size()>historyLimit) { tx.erase(txKeys.front()); txKeys.pop_front(); }
    evidence(id,"requested");
    return id;
}
void Engine::evidence(std::string const& id,const char* state,O const& extras) {
    auto record=tx.at(id);
    auto data=obj({{"attemptId",val(id)},{"status",val(state)},{"channelEpoch",get(record,"channelEpoch")},
        {"timeNs",dec(now)},{"simulated",val(true)}});
    for (auto const& entry:extras) data.Insert(entry.Key(),entry.Value());
    if (has(record,"runId")) {
        put(data,"runId",get(record,"runId")); put(data,"slotIndex",get(record,"slotIndex"));
    }
    array(record,"evidence").Append(data);
    put(record,"status",val(state));
    emit("TxEvidence",data);
}
void Engine::transmit(std::string const& id,Frame const& f,U wireAttempt) {
    if (!online || !armed || busOff) { evidence(id,"canceled"); return; }
    auto current=std::exchange(fault,"");
    if (current=="queueFull" || current=="rejected" || current=="outcomeUnknown") {
        evidence(id,current.c_str());
        if (current=="outcomeUnknown") flush("OutcomeUnknown");
        return;
    }
    put(tx.at(id),"writeStartNs",dec(now));
    auto tick=uint32_t(now/1000);
    auto bytes=bridge::encode({3,++wireSeq,bridge::encode_rx({epoch,wireAttempt,{{tick,f.id,f.bytes}}})});
    for (auto packet:bridgeInbound.feed(bytes)) {
        if (packet.type!=3) continue;
        packet.type=2;
        auto accepted=bridge::decode_rx(packet);
        if (accepted.epoch!=epoch || accepted.first!=wireAttempt || accepted.records.size()!=1) continue;
        put(tx.at(id),"writeReturnNs",dec(now));
        evidence(id,"controllerAccepted",obj({{"source",val("virtual-dicv3")}}));
        auto const& controllerFrame=accepted.records.front();
        auto frame=make_frame({controllerFrame.id,controllerFrame.data},"tx",controllerFrame.tick,now,id);
        auto ref=obj({{"sessionId",val(session)},{"seq",get(frame,"seq")}});
        put(tx.at(id),"frameRef",ref);
        if (current!="noObservation") {
            auto bus=bridge::encode({2,packet.seq,bridge::encode_rx(accepted)});
            for (auto const& delivery:peerIncoming.feed(bus)) {
                auto decoded=bridge::decode_rx(delivery);
                if (decoded.epoch!=epoch || !peerAttempts.insert(decoded.first).second) continue;
                if (peerAttempts.size()>historyLimit) peerAttempts.erase(peerAttempts.begin());
                auto const& observed=decoded.records.front();
                evidence(id,"externallyObserved",obj({{"source",val("virtual-peer")},{"correlation",val("wireAttempt")},
                    {"wireAttempt",dec(decoded.first)},{"frame",raw_json({observed.id,observed.data})},{"frameRef",ref}}));
            }
        }
    }
}
void Engine::run_state(Run& r,std::string_view state,std::string_view reason) {
    r.state=state;
    emit("RunState",obj({{"runId",val(r.id)},{"senderId",val(r.sender)},{"state",val(state)},
        {"reason",val(reason)},{"configRevision",val(r.active.revision)},{"channelEpoch",dec(epoch)}}));
}
void Engine::flush(std::string_view reason) {
    armed=false;
    ++generation;
    while (!pending.empty()) {
        auto p=std::move(pending.front()); pending.pop_front();
        evidence(p.id,"canceled");
    }
    for (auto& [id,r]:runs) if (r.state=="running" || r.state=="paused") run_state(r,"needsRearm",reason);
    emit("TxDisarmed",obj({{"reason",val(reason)},{"armedGeneration",dec(generation)}}));
}
Message const& Engine::lookup(O const& f) const {
    auto rev=uint_string(f,"dbcRevision",binding);
    auto target=str(f,"message");
    require(!target.empty() && bindings.contains(rev),"Unknown DBC message or revision","StaleRevision");
    Message const* out=nullptr;
    auto const& mapping=bindings.at(rev);
    for (auto const& h:mapping.hashes) for (auto const& m:databases.at(h).messages)
        if (m.name==target && !m.extended && !m.fd) {
            if (auto selection=mapping.choices.find(m.id);selection!=mapping.choices.end() && h!=selection->second) continue;
            require(!out,"Ambiguous DBC message name","DbcCollision");
            out=&m;
        }
    require(out!=nullptr,"DBC message absent or incompatible","UnsupportedCapability");
    require(definitions(out->id,rev).size()==1,"DBC lookup collides on CAN ID","DbcCollision");
    return *out;
}
Frame Engine::build_frame(O const& f,A const& gens,U elapsed,U accepted,bool validate) const {
    auto dbcMode=has(f,"message");
    auto values=dbcMode ? parse(dump(object(f,"signals"))) : O{};
    const Message* msg=dbcMode ? &lookup(f) : nullptr;
    std::set<std::string> signalWriters;
    for (auto const& item:gens) {
        auto g=item.GetObject(),target=object(g,"target");
        if (!has(target,"signal")) continue;
        auto name=str(target,"signal");
        require(msg && signalWriters.insert(name).second,"Invalid or duplicate signal generator","Overlap");
        auto signal=std::ranges::find_if(msg->signals,[&](auto const& s){return s.name==name;});
        require(signal!=msg->signals.end() && signal->mux!="M","Invalid generator signal or dynamic mux");
        put(values,name,val(generator(g,elapsed,accepted)));
        if (validate) {
            auto kind=str(g,"type");
            double lo=0,hi=0;
            if (kind=="sine") {lo=num(g,"offset")-num(g,"amplitude"); hi=num(g,"offset")+num(g,"amplitude");}
            if (kind=="square") {lo=num(g,"low");hi=num(g,"high");}
            if (kind=="ramp") {lo=num(g,"start");hi=num(g,"end");}
            if (kind=="counter") {lo=num(g,"min");hi=num(g,"max");}
            if (kind!="constant") {
                // All signals are checked after every generator has supplied its base value.
                require(std::min(lo,hi)>=signal->min && std::max(lo,hi)<=signal->max,
                    "Generator exceeds declared signal range","OutOfRange");
            }
        }
    }
    Frame out=msg ? Frame{msg->id,encode(*msg,values)} : raw_frame(f);
    std::set<int> used;
    if (msg) for (auto const& s:msg->signals) if (has(values,s.name))
        for (auto bit:bits(s.start,s.width,s.motorola,msg->length)) used.insert(bit);
    for (auto const& item:gens) {
        auto g=item.GetObject(),target=object(g,"target");
        if (has(target,"signal")) continue;
        auto order=str(target,"order","lsb0Linear");
        require(order=="lsb0Linear" || order=="dbcMotorola","Unknown raw bit order");
        auto width=integer(target,"bitLength");
        auto pos=bits(integer(target,"startBit",-1),width,order=="dbcMotorola",unsigned(out.bytes.size()));
        for (auto bit:pos) require(used.insert(bit).second,"Overlapping generator or DBC bits","Overlap");
        auto signedField=boolean(target,"signed");
        auto upper=std::ldexp(1.0,width-int(signedField));
        auto fits=[&](double v){return std::isfinite(v) && std::round(v)>=(signedField?-upper:0) && std::round(v)<upper;};
        auto v=std::round(generator(g,elapsed,accepted));
        require(fits(v),"Raw generator exceeds bitfield","OutOfRange");
        if (validate) {
            auto kind=str(g,"type");
            if (kind=="sine") require(fits(num(g,"offset")-num(g,"amplitude")) && fits(num(g,"offset")+num(g,"amplitude")),"Sine exceeds bitfield","OutOfRange");
            if (kind=="square") require(fits(num(g,"low")) && fits(num(g,"high")),"Square exceeds bitfield","OutOfRange");
            if (kind=="ramp") require(fits(num(g,"start")) && fits(num(g,"end")),"Ramp exceeds bitfield","OutOfRange");
            if (kind=="counter") require(fits(num(g,"min")) && fits(num(g,"max")),"Counter exceeds bitfield","OutOfRange");
        }
        write_bits(out.bytes,pos,signedField ? std::bit_cast<U>(int64_t(v)) : U(v));
    }
    return out;
}
Sender Engine::sender_config(O const& input,unsigned revision) const {
    channel(input);
    require(str(input,"schedulingMode","device")=="device","Virtual timing is a device profile","TimingUnqualified");
    auto period=integer(input,"periodMs");
    require(period>=1 && period<=3600000,"Virtual period must be at least one millisecond","TimingUnqualified");
    auto late=integer(input,"latenessBudgetUs");
    require(late>=0 && U(late)<U(period)*1000,"Lateness budget must be shorter than period");
    auto config=parse(dump(input)),frame=object(config,"frame");
    if (has(frame,"message") && !has(frame,"dbcRevision")) put(frame,"dbcRevision",dec(binding));
    build_frame(frame,array(config,"generators"),0,0,true);
    return {config,revision,U(period)*ms,U(late)*1000};
}
Engine::Binding Engine::load_binding(O const& input) const {
    Binding next;
    for (auto const& v:array(input,"hashes")) {
        auto h=narrow(v.GetString());
        require(databases.contains(h) && std::ranges::find(next.hashes,h)==next.hashes.end(),"Unknown or duplicate DBC hash");
        next.hashes.push_back(h);
    }
    for (auto const& v:array(input,"choices")) {
        auto choice=v.GetObject();
        auto id=integer(choice,"id",-1);
        auto h=str(choice,"sha256");
        require(id>=0 && id<=0x7ff && std::ranges::find(next.hashes,h)!=next.hashes.end(),"Invalid bind choice");
        auto const& messages=databases.at(h).messages;
        require(std::ranges::any_of(messages,[&](auto const& m){return m.id==unsigned(id) && !m.extended && !m.fd;}),
            "Chosen snapshot does not contain this Classical standard ID");
        require(next.choices.emplace(unsigned(id),h).second,"Multiple choices for ID");
    }
    return next;
}
O Engine::binding_json(Binding const& mapping) const {
    A hashes,choices;
    for (auto const& h:mapping.hashes) hashes.Append(val(h));
    for (auto const& [id,hash]:mapping.choices) choices.Append(obj({{"id",val(id)},{"sha256",val(hash)}}));
    return obj({{"hashes",hashes},{"choices",choices}});
}
O Engine::project_snapshot() const {
    A dbcs,mappings,drafts;
    size_t bytes=0;
    for (auto const& [hash,d]:databases) {
        bytes+=d.text.size();
        require(bytes<=450000,"Project DBC snapshots exceed the v1 project budget","QueueFull");
        auto data=bridge::hex(std::span(reinterpret_cast<const uint8_t*>(d.text.data()),d.text.size()));
        std::erase(data,' ');
        dbcs.Append(obj({{"sha256",val(hash)},{"name",val(d.name)},{"encoding",val(d.encoding)},{"dataHex",val(data)}}));
    }
    for (auto const& [rev,mapping]:bindings) {
        auto entry=binding_json(mapping);
        put(entry,"revision",dec(rev));
        mappings.Append(entry);
    }
    for (auto const& [id,sender]:senders) drafts.Append(sender.config);
    auto snapshot=obj({{"version",val(1)},{"channelKey",val(key)},{"activeBinding",dec(binding)},
        {"databases",dbcs},{"bindings",mappings},{"senders",drafts}});
    require(dump(snapshot).size()<1000000,"Project snapshot exceeds the v1 message budget","QueueFull");
    return snapshot;
}
O Engine::restore_project(O const& project) {
    channel(project);
    require(integer(project,"version")==1,"Unsupported Core project version","UnsupportedVersion");
    auto input=std::map<U,O>{};
    auto active=uint_string(project,"activeBinding");
    for (auto const& entry:array(project,"bindings")) {
        auto mapping=entry.GetObject();
        require(input.emplace(uint_string(mapping,"revision"),mapping).second,"Duplicate project binding revision");
    }
    require(input.contains(active) && input.size()+bindings.size()<=256,"Project bindings are missing or exceed available revisions");
    auto drafts=array(project,"senders");
    require(drafts.Size()<=64,"Project sender limit reached");
    auto baseline=binding;
    auto next=binding;
    std::vector<std::string> newDatabases;
    O remap;
    std::map<std::string,Sender> loaded;
    try {
        for (auto const& entry:array(project,"databases")) {
            auto d=entry.GetObject();
            auto data=bridge::unhex(str(d,"dataHex"),450000);
            auto expected=str(d,"sha256");
            auto contents=std::string(data.begin(),data.end());
            require(hash_bytes(contents)==expected,"Project snapshot hash mismatch","DbcInvalid");
            if (databases.contains(expected)) continue;
            require(databases.size()<32,"Project reaches the DBC snapshot limit","QueueFull");
            auto dbc=import_dbc(std::move(contents),str(d,"name"),str(d,"encoding"));
            newDatabases.push_back(expected);
            databases.emplace(expected,std::move(dbc));
        }
        for (auto const& [rev,mapping]:input) if (rev!=active) {
            bindings.emplace(++next,load_binding(mapping));
            put(remap,std::to_string(rev),dec(next));
        }
        bindings.emplace(++next,load_binding(input.at(active)));
        put(remap,std::to_string(active),dec(next));
        for (auto const& draft:drafts) {
            auto config=parse(dump(draft));
            auto frame=object(config,"frame");
            if (has(frame,"message")) {
                auto old=str(frame,"dbcRevision",std::to_string(active));
                require(has(remap,old),"Sender references an absent project binding","StaleRevision");
                put(frame,"dbcRevision",get(remap,old));
            }
            auto id="s"+std::to_string(loaded.size()+1);
            loaded.emplace(id,sender_config(config,1));
        }
    } catch (...) {
        bindings.erase(bindings.upper_bound(baseline),bindings.end());
        for (auto const& hash:newDatabases) databases.erase(hash);
        throw;
    }
    flush("ProjectLoaded");
    panel->stop_all();
    binding=next;
    senders=std::move(loaded);
    dedup.clear(); dedupKeys.clear();
    emit("BindingChanged",obj({{"bindingRevision",dec(binding)},{"channelKey",val(key)}}));
    return obj({{"bindingRevision",dec(binding)},{"bindingRemap",remap},{"cursor",dec(cursor)},{"channel",status()}});
}
void Engine::schedule() {
    unsigned budget=16;
    for (auto& [runId,r]:runs) {
        if (r.state!="running" || now<r.start+r.slot*r.active.period) continue;
        auto period=r.active.period;
        auto current=(now-r.start)/period;
        if (current>r.slot) {
            emit("SlotGap",obj({{"runId",val(runId)},{"fromSlot",dec(r.slot)},{"toSlot",dec(current-1)},{"reason",val("DeadlineMissed")}}));
            r.slot=current;
        }
        U slot=r.slot++, deadline=r.start+slot*period;
        if (now-deadline>r.active.lateness || budget==0) {
            emit("SlotGap",obj({{"runId",val(runId)},{"fromSlot",dec(slot)},{"toSlot",dec(slot)},
                {"reason",val(budget==0?"SimulatorBudget":"DeadlineMissed")}}));
            continue;
        }
        --budget;
        try {
            auto f=build_frame(object(r.active.config,"frame"),array(r.active.config,"generators"),slot*period,r.accepted);
            auto id=new_tx(f,obj({{"runId",val(runId)},{"slotIndex",dec(slot)},{"deadlineNs",dec(deadline)},
                {"configRevision",val(r.active.revision)}}));
            transmit(id,f,attempts);
            auto status=str(tx.at(id),"status");
            if (status=="controllerAccepted" || status=="externallyObserved") ++r.accepted;
        } catch (Error const& e) { run_state(r,"failed",e.code); }
        catch (std::exception const&) { run_state(r,"failed","InvalidArgument"); }
    }
}
void Engine::tick(U t) {
    require(t>=now,"Virtual clock cannot go backwards");
    now=t;
    for (unsigned n=0;n<16 && !pending.empty();++n) {
        auto p=std::move(pending.front()); pending.pop_front();
        transmit(p.id,p.frame,p.wireAttempt);
    }
    schedule();
    panel->tick(now);
}
O Engine::dispatch(std::string const& op,O const& a) {
    if (op=="channels.list") return obj({{"channels",arr({caps()})}});
    if (op=="channels.getCapabilities" || op=="channels.status") {
        channel(a);
        return op=="channels.status" ? status() : caps();
    }
    if (op=="channels.open") {
        channel(a);
        auto bus=object(a,"busConfig");
        require(str(a,"mode","normal")=="normal" && str(a,"access","exclusive")=="exclusive" &&
            str(bus,"frameFormat","classical")=="classical" && integer(bus,"nominalBitrate",1000000)==1000000,
            "Virtual DICV3 profile is Classical, 1 Mbit/s, exclusive","UnsupportedCapability");
        require(!online,"Channel already open","ChannelBusy");
        incoming={}; bridgeInbound={}; peerIncoming={};
        auto hello=bridge_control(obj({{"type",val("hello")},{"requestId",val("hello-1")},
            {"version",val(1)},{"nonce",val(session+"-"+std::to_string(epoch+1))}}));
        require(str(hello,"type")=="welcome" && integer(hello,"version")==1 &&
            str(hello,"nonce")==session+"-"+std::to_string(epoch+1),"Incompatible virtual bridge","BridgeProtocolError");
        auto opened=bridge_control(obj({{"type",val("open")},{"requestId",val("open-1")},{"channelEpoch",dec(epoch+1)}}));
        require(str(opened,"type")=="opened" && uint_string(opened,"channelEpoch")==epoch+1 &&
            str(opened,"portId")=="can0","Bridge session mismatch","BridgeProtocolError");
        ++epoch; ++generation; armed=false; online=true; busOff=false; rxSeen=rxWireSeq=wireSeq=0;
        fault.clear(); peerAttempts.clear();
        emit("ChannelOpened",status());
        return status();
    }
    if (op=="channels.close" || op=="sim.disconnect" || op=="sim.busOff") {
        channel(a);
        if (online && has(a,"channelEpoch")) require(uint_string(a,"channelEpoch")==epoch,"Channel epoch changed","StaleEpoch");
        if (online) {
            flush(op);
            online=false; busOff=op=="sim.busOff";
            emit(busOff?"BusStateChanged":"ChannelClosed",status());
        }
        return status();
    }
    if (op=="channels.arm") {
        channel(a);
        require(uint_string(a,"channelEpoch")==epoch,"Channel epoch changed","StaleEpoch");
        require(!busOff,"Virtual bus off","BusOff");
        require(online,"Channel closed","Disconnected");
        require(uint_string(a,"armedGeneration")==generation,"Arm generation changed","NeedsArm");
        if (!armed) { armed=true; ++generation; emit("TxArmed",status()); }
        return status();
    }
    if (op=="events.read") return events(uint_string(a,"afterCursor"),unsigned(std::clamp(integer(a,"limit",128),1,128)),str(a,"topic","all"),false);
    if (op=="frames.read") {
        U after=uint_string(a,"afterSeq");
        if (!frameRing.empty() && after<frameRing.front().first-1)
            throw Error("HistoryExpired","Frame cursor outside ring",obj({{"oldestSeq",dec(frameRing.front().first)}}));
        A frames;
        auto limit=unsigned(std::clamp(integer(a,"limit",128),1,128));
        for (auto const& [seq,f]:frameRing) if (seq>after && frames.Size()<limit) { frames.Append(f); after=seq; }
        return obj({{"frames",frames},{"seq",dec(after)}});
    }
    if (op=="sim.peerSend") return rx({has(a,"frame")?raw_frame(object(a,"frame")):Frame{0x321,{0x11,0x22,0x33}}},a);
    if (op=="sim.peerBatch") {
        std::vector<Frame> frames;
        auto batch=array(a,"frames");
        require(batch.Size()>=1 && batch.Size()<=32,"Virtual batch must contain 1 to 32 frames");
        for (auto const& item:batch) frames.push_back(raw_frame(item.GetObject()));
        return rx(frames,a);
    }
    if (op=="sim.nextTxFault") {
        auto f=str(a,"fault");
        require(f=="queueFull" || f=="rejected" || f=="outcomeUnknown" || f=="noObservation","Unknown TX fault");
        fault=f;
        return obj({{"fault",val(f)}});
    }
    if (op=="tx.send") return remember(op,a,[&]{
        permit(a);
        require(pending.size()<queueLimit,"Core TX queue is full","QueueFull");
        auto f=build_frame(object(a,"frame"),arr(),0,0);
        auto id=new_tx(f,obj());
        pending.push_back({id,std::move(f),attempts});
        return obj({{"attemptId",val(id)},{"status",val("queued")}});
    });
    if (op=="tx.get") {
        auto id=str(a,"attemptId");
        require(tx.contains(id),"Unknown TX attempt","HistoryExpired");
        return tx.at(id);
    }
    if (op=="dbc.import") {
        require(databases.size()<32,"DBC snapshot limit reached","QueueFull");
        auto text=has(a,"dataHex") ? bridge::unhex(str(a,"dataHex"),1000000) : bridge::Bytes{};
        auto dbc=import_dbc(has(a,"dataHex")?std::string(text.begin(),text.end()):str(a,"text"),str(a,"name","import.dbc"),
            str(a,"encoding",has(a,"dataHex")?"cp1252":"utf-8"));
        auto hash=dbc.hash;
        auto count=dbc.messages.size();
        databases.try_emplace(hash,std::move(dbc));
        return obj({{"sha256",val(hash)},{"parserVersion",val("canview-native-1")},{"messageCount",val(count)},{"diagnostics",arr()}});
    }
    if (op=="dbc.bind") {
        channel(a);
        require(uint_string(a,"expectedRevision")==binding,"Binding changed","StaleRevision");
        require(bindings.size()<256,"Binding snapshot limit reached","QueueFull");
        auto next=load_binding(a);
        bindings.emplace(++binding,std::move(next));
        emit("BindingChanged",obj({{"bindingRevision",dec(binding)},{"channelKey",val(key)}}));
        return obj({{"bindingRevision",dec(binding)}});
    }
    if (op=="dbc.list") {
        A list;
        for (auto const& [hash,d]:databases) {
            A messages;
            for (auto const& m:d.messages) {
                A signals;
                for (auto const& s:m.signals) signals.Append(val(s.name));
                messages.Append(obj({{"name",val(m.name)},{"id",val(m.id)},{"signals",signals},
                    {"frameFormat",val(m.fd?"canFd":"classical")},{"idFormat",val(m.extended?"extended":"standard")}}));
            }
            list.Append(obj({{"sha256",val(hash)},{"name",val(d.name)},{"encoding",val(d.encoding)},{"messages",messages}}));
        }
        auto result=binding_json(bindings.at(binding));
        put(result,"databases",list);
        put(result,"bindingRevision",dec(binding));
        return result;
    }
    if (op=="project.snapshot") return project_snapshot();
    if (op=="project.restore") return restore_project(object(a,"project"));
    if (op=="senders.stopAll") {
        flush("StopAll");
        panel->stop_all();
        emit("StopAll",status());
        return status();
    }
    if (op=="senders.preview") {
        auto config=sender_config(a,1);
        return raw_json(build_frame(object(config.config,"frame"),array(config.config,"generators"),0,0));
    }
    if (op=="senders.create") {
        require(senders.size()<64,"Sender limit reached","QueueFull");
        auto config=sender_config(a,1);
        auto id="s"+std::to_string(senders.size()+1);
        senders.emplace(id,std::move(config));
        return obj({{"senderId",val(id)},{"revision",val(1)}});
    }
    if (op=="senders.list" || op=="senders.get" || op=="senders.update" || op=="senders.start") {
        auto id=str(a,"senderId");
        if (op=="senders.list") {
            A list;
            for (auto const& [name,c]:senders) list.Append(obj({{"senderId",val(name)},{"revision",val(c.revision)},{"config",c.config}}));
            return obj({{"senders",list}});
        }
        require(senders.contains(id),"Unknown sender");
        auto& current=senders.at(id);
        if (op=="senders.get") return obj({{"senderId",val(id)},{"revision",val(current.revision)},{"config",current.config}});
        if (op=="senders.start") return remember(op,a,[&]{
            permit(a);
            require(integer(a,"expectedRevision")==int(current.revision),"Sender changed","StaleRevision");
            for (auto const& [runId,r]:runs)
                require(r.sender!=id || (r.state!="running" && r.state!="paused"),"Sender already active","ChannelBusy");
            if (runs.size()>=256) {
                auto old=std::ranges::find_if(runs,[](auto const& item){return item.second.state!="running" && item.second.state!="paused";});
                if (old!=runs.end()) runs.erase(old);
            }
            auto runId="run"+std::to_string(++runIds);
            auto [it,_]=runs.emplace(runId,Run{runId,id,"running",current,now});
            run_state(it->second,"running");
            return obj({{"runId",val(runId)},{"state",val("running")},{"configRevision",val(current.revision)}});
        });
        require(integer(a,"expectedRevision")==int(current.revision),"Sender changed","StaleRevision");
        auto next=sender_config(object(a,"config"),current.revision+1);
        for (auto const& [runId,r]:runs) if (r.sender==id && (r.state=="running" || r.state=="paused")) {
            require(next.period==r.active.period && next.lateness==r.active.lateness &&
                dump(array(next.config,"generators"))==dump(array(r.active.config,"generators")),
                "Stop sender before timing or generator change","ChannelBusy");
            auto before=object(r.active.config,"frame"),after=object(next.config,"frame");
            require(str(before,"message")==str(after,"message") && uint_string(before,"dbcRevision")==uint_string(after,"dbcRevision") &&
                integer(before,"id")==integer(after,"id") && integer(before,"dlc")==integer(after,"dlc"),
                "Stop sender before target, DLC or DBC change","ChannelBusy");
            auto const& oldSignals=object(before,"signals");
            auto const& newSignals=object(after,"signals");
            if (has(before,"message")) for (auto const& signal:lookup(before).signals) if (signal.mux=="M")
                require(num(oldSignals,signal.name)==num(newSignals,signal.name),"Stop sender before mux change","ChannelBusy");
        }
        current=next;
        for (auto& [runId,r]:runs) if (r.sender==id && (r.state=="running" || r.state=="paused")) {
            r.active=next;
            run_state(r,r.state,"ConfigUpdated");
        }
        return obj({{"senderId",val(id)},{"revision",val(current.revision)}});
    }
    if (op=="senders.pause" || op=="senders.resume" || op=="senders.stop" || op=="senders.status") {
        auto id=str(a,"runId");
        require(runs.contains(id),"Unknown run");
        auto& r=runs.at(id);
        if (op=="senders.stop") run_state(r,"stopped","RunStop");
        if (op=="senders.pause") {
            require(r.state=="running","Run is not running");
            r.pausedAt=now; run_state(r,"paused");
        }
        if (op=="senders.resume") {
            permit(a);
            require(r.state=="paused","Run is not paused");
            r.start+=now-r.pausedAt; run_state(r,"running");
        }
        return obj({{"runId",val(id)},{"state",val(r.state)},{"nextSlot",dec(r.slot)},{"accepted",dec(r.accepted)}});
    }
    if (op=="deployment.simulate") {
        auto action=str(a,"action");
        if (action=="validate") deployment="validated";
        else if (action=="build" && deployment=="validated") deployment="built";
        else if (action=="flash" && deployment=="built") deployment="flashed";
        else if (action=="verify" && deployment=="flashed") deployment="verified";
        else throw Error("InvalidArgument","Complete the preceding virtual deployment stage");
        auto result=obj({{"action",val(action)},{"state",val(deployment)},{"profile",val("DICV3")},{"simulated",val(true)}});
        emit("Deployment",result);
        return result;
    }
    if (op.starts_with("panels.") || op.starts_with("checks.") || op.starts_with("signals.") ||
        op.starts_with("fixture.") || op.starts_with("sim.bms")) {
        auto result=panel->dispatch(op,a);
        if (op=="signals.snapshot") put(result,"snapshotCursor",dec(cursor));
        return result;
    }
    throw Error("UnknownOperation","Unknown operation "+op);
}
}
