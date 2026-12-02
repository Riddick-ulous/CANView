#include "panel.hpp"
#include "dbc.hpp"
#include <algorithm>
#include <set>

namespace cvw {
namespace {
constexpr U ms=1000000;
constexpr auto channelKey="demo:bms-main";
constexpr auto baseline="baseline.lv";
constexpr auto relay="relay.air_n";
constexpr auto demoDbc=R"dbc(VERSION "synthetic BMS demo 1"
NS_ :
BS_:
BU_: BMS Fixture
BO_ 272 BMS_Status: 8 BMS
 SG_ RuntimeSeconds : 0|16@1+ (1,0) [0|65535] "s" Fixture
 SG_ PorState_n : 16|1@1+ (1,0) [0|1] "" Fixture
 SG_ ScLatched : 17|1@1+ (1,0) [0|1] "" Fixture
 SG_ DangerVoltage : 18|1@1+ (1,0) [0|1] "" Fixture
 SG_ AirNSwitch : 19|1@1+ (1,0) [0|1] "" Fixture
 SG_ AirNIntended : 20|1@1+ (1,0) [0|1] "" Fixture
 SG_ HvReady : 21|1@1+ (1,0) [0|1] "" Fixture
 SG_ DeveloperMode : 22|1@1+ (1,0) [0|1] "" Fixture
BO_ 273 BMS_SafetyDiag: 8 BMS
 SG_ SchedulerHealthy : 0|1@1+ (1,0) [0|1] "" Fixture
 SG_ WatchdogFeedEnabled : 1|1@1+ (1,0) [0|1] "" Fixture
 SG_ FaultActiveBitmapLo : 8|8@1+ (1,0) [0|255] "" Fixture
BO_ 274 BMS_Analog: 8 BMS
 SG_ Vdda : 0|16@1+ (0.001,0) [0|5] "V" Fixture
 SG_ AirNActualState : 16|8@1+ (1,0) [0|2] "" Fixture
 SG_ RawVrefInt : 24|16@1+ (1,0) [0|4095] "" Fixture
 SG_ VAccuAnalog : 40|8@1+ (0.1,0) [0|25.5] "V" Fixture
 SG_ VVehiAnalog : 48|8@1+ (0.1,0) [0|25.5] "V" Fixture
 SG_ VDcdcAnalog : 56|8@1+ (0.1,0) [0|25.5] "V" Fixture
VAL_ 274 AirNActualState 0 "OPEN" 1 "CLOSED" 2 "INVALID";
BA_ "VFrameFormat" BO_ 272 14;
BA_ "VFrameFormat" BO_ 273 14;
BA_ "VFrameFormat" BO_ 274 14;
)dbc";
bool registered(std::string const& check) { return check==baseline || check==relay; }
void allowed_action(O const& action,std::set<std::string> const& checks) {
    auto op=str(action,"op");
    require((op=="checks.start" && checks.contains(str(action,"checkId"))) ||
        (op=="checks.stop" && str(action,"scope")=="activeRun") ||
        (op=="senders.stopAll" && str(action,"scope")=="core"),"Unregistered panel action");
}
std::string cache_key(O const& args) {
    auto key=str(args,"clientKey");
    require(!key.empty() && key.size()<=128,"A stable clientKey is required");
    return key;
}
}
Panel::Panel(std::string id,O document,Emit publisher) : reference(document), emit(std::move(publisher)),
    session(std::move(id)),dbcHash(hash_bytes(demoDbc)) {
    validate(document);
    for (auto const& entry:array(document,"checkCatalog")) {
        auto check=entry.GetObject();
        catalog.emplace(str(check,"id"),check);
    }
}
O Panel::validate(O const& document) const {
    require(str(document,"kind")=="CanToolProjectPanel" && integer(document,"schemaVersion")==1 &&
        !str(document,"panelId").empty() && integer(document,"panelRevision")>0,"Unsupported project panel schema");
    auto binding=object(document,"bindings");
    std::set<std::string> channels,databases,checks,tabs,profiles;
    for (auto const& v:array(binding,"channels")) {
        auto o=v.GetObject();
        auto alias=str(o,"alias");
        require(!alias.empty() && channels.insert(alias).second,"Invalid panel channel alias");
    }
    for (auto const& v:array(binding,"databases")) {
        auto alias=str(v.GetObject(),"alias");
        require(!alias.empty() && databases.insert(alias).second,"Invalid panel DBC alias");
    }
    require(channels.contains(str(binding,"defaultChannel")) && databases.contains(str(binding,"defaultDbc")),"Panel defaults do not resolve");
    for (auto const& v:array(document,"profiles")) {
        auto id=str(v.GetObject(),"id");
        require(!id.empty() && profiles.insert(id).second,"Invalid panel profile ID");
    }
    for (auto const& entry:array(document,"checkCatalog")) {
        auto check=entry.GetObject();
        auto id=str(check,"id");
        require(!id.empty() && checks.insert(id).second,"Duplicate/empty check ID");
        for (auto const& v:array(check,"profiles")) require(profiles.contains(narrow(v.GetString())),"Unknown check profile");
        for (auto const& s:array(check,"steps")) for (auto const& expectation:array(s.GetObject(),"expect")) {
            auto op=str(expectation.GetObject(),"operator");
            require(op=="equals" || op=="stateIs","Unregistered check expression");
        }
    }
    static const std::set<std::string> widgetTypes{"states","values","conditionLight","plot","relayTable","analogTable",
        "button","faultTable","pagedMatrix","serviceJournal","checkList","runTimeline","resultTable","signalBrowser","trace"};
    for (auto const& t:array(document,"tabs")) {
        auto tab=t.GetObject();
        auto id=str(tab,"id");
        require(!id.empty() && tabs.insert(id).second,"Duplicate/empty tab ID");
        for (auto const& w:array(tab,"widgets")) {
            auto widget=w.GetObject();
            require(widgetTypes.contains(str(widget,"type")),"Unregistered widget type");
            if (has(widget,"action")) allowed_action(object(widget,"action"),checks);
            if (has(widget,"channel")) require(channels.contains(str(widget,"channel")),"Unknown widget channel");
            if (has(widget,"database")) require(databases.contains(str(widget,"database")),"Unknown widget DBC");
            for (auto const& row:array(widget,"rows"))
                if (auto o=row.GetObject();has(o,"action")) allowed_action(object(o,"action"),checks);
        }
    }
    require(!tabs.empty(),"Panel has no tabs");
    auto bar=object(document,"sessionBar");
    for (auto const& action:array(bar,"actions")) allowed_action(action.GetObject(),checks);
    return obj({{"valid",val(true)},{"diagnostics",arr()},{"tabs",val(tabs.size())}});
}
void Panel::refresh() {
    if (signalFault=="stale" || signalFault=="gap") return;
    if (samples && clock-lastSample<50*ms) return;
    ++samples; lastSample=clock;
    static const Dbc dbc=import_dbc(demoDbc,"bms-demo.dbc","utf-8");
    auto actual=signalFault=="invalidActual" ? 2 : int(output);
    std::vector<O> physical{
        obj({{"RuntimeSeconds",val((clock/(1000*ms))%65536)},{"PorState_n",val(1)},{"ScLatched",val(0)},
            {"DangerVoltage",val(0)},{"AirNSwitch",val(int(output))},{"AirNIntended",val(int(output))},
            {"HvReady",val(0)},{"DeveloperMode",val(int(serviceActive))}}),
        obj({{"SchedulerHealthy",val(1)},{"WatchdogFeedEnabled",val(1)},{"FaultActiveBitmapLo",val(0)}}),
        obj({{"Vdda",val(3.30+0.008*std::sin(double(clock)/(1000*ms)))},{"AirNActualState",val(actual)},
            {"RawVrefInt",val(1500)},{"VAccuAnalog",val(0)},{"VVehiAnalog",val(0)},{"VDcdcAnalog",val(0)}})
    };
    A batch;
    for (size_t i=0;i<dbc.messages.size();++i) {
        auto const& m=dbc.messages[i];
        auto bytes=encode(m,physical[i]);
        auto decoded=decode(m,bytes);
        auto seq=++wireCursor;
        auto ref=obj({{"sessionId",val(session)},{"seq",dec(seq)}});
        put(decoded,"frameRef",ref); put(decoded,"dbcHash",val(dbcHash)); put(decoded,"bindingRevision",dec(1));
        auto frame=obj({{"sessionId",val(session)},{"seq",dec(seq)},{"channelKey",val(channelKey)},{"channelEpoch",dec(1)},
            {"direction",val("rx")},{"kind",val("data")},{"id",val(m.id)},{"idFormat",val("standard")},{"frameFormat",val("canFd")},
            {"brs",val(true)},{"dlc",val(bytes.size())},{"dataHex",val(bridge::hex(bytes))},{"bindingRevision",dec(1)},
            {"stamp",obj({{"measurementNs",dec(clock)},{"hostIngressNs",dec(clock)},{"clockDomain",val("virtual-bms")}})},
            {"decode",decoded},{"simulated",val(true)}});
        emit("BmsFrame",frame);
        for (auto const& item:object(decoded,"signals")) {
            auto name=m.name+"."+narrow(item.Key());
            auto sample=parse(dump(item.Value()));
            put(sample,"signalId",val(name)); put(sample,"measurementNs",dec(clock)); put(sample,"rxSeq",dec(seq));
            put(sample,"sessionId",val(session)); put(sample,"channelKey",val(channelKey)); put(sample,"channelEpoch",dec(1));
            put(sample,"dbcHash",val(dbcHash)); put(sample,"clockDomain",val("virtual-bms")); put(sample,"simulated",val(true));
            put(sample,"quality",val("FRESH"));
            values.insert_or_assign(name,sample);
            batch.Append(sample);
        }
    }
    emit("SignalBatch",obj({{"samples",batch},{"channelKey",val(channelKey)},{"channelEpoch",dec(1)}}));
}
O Panel::verdict(Run const& r) const {
    auto result=obj({{"runId",val(r.id)},{"checkId",val(r.check)},{"panelInstanceId",val(r.instance)},
        {"state",val(r.state)},{"step",val(r.step)},{"stepRevision",val(r.stepRevision)},{"mode",val("demo")},
        {"deadlineNs",dec(r.deadline)},{"result",val(r.result)},{"simulated",val(true)},
        {"channelEpoch",dec(1)},{"dbcHash",val(dbcHash)},{"evidence",r.evidence},{"cleanup",r.cleanup}});
    if (r.state=="waitingOperator") put(result,"prompt",obj({{"promptId",val("confirm-lv")},
        {"message",val("Boardrevision, Rework, LV-Versorgung und abgeschaltete virtuelle TS-Prüfquelle bestätigen")}}));
    return result;
}
void Panel::state(Run& r,std::string next,std::string step) {
    r.state=std::move(next); r.step=std::move(step); ++r.stepRevision;
    auto snapshot=verdict(r);
    history.insert_or_assign(r.id,snapshot);
    emit("CheckState",parse(dump(snapshot)));
}
bool Panel::service(Run& r,unsigned command,unsigned mask,bool keepalive) {
    auto cursorBefore=wireCursor;
    auto requestSequence=sequence;
    auto requestAlive=alive;
    auto attempt="bms-a"+std::to_string(++wireCursor);
    auto requested=obj({{"runId",val(r.id)},{"attemptId",val(attempt)},{"command",val(command)},{"mask",val(mask)},
        {"alive",val(requestAlive)},{"sequence",val(requestSequence)},{"keepalive",val(keepalive)},
        {"requestId",val(0x120)},{"responseId",val(0x121)},{"channelEpoch",dec(1)},{"afterCursor",dec(cursorBefore)},
        {"simulated",val(true)},{"timeNs",dec(clock)}});
    put(requested,"status",val("requested"));
    emit("ServiceEvidence",parse(dump(requested)));
    auto fault=std::exchange(serviceFault,"");
    if (fault=="outcomeUnknown" || fault=="rejected") {
        put(requested,"status",val(fault)); r.evidence.Append(requested); emit("ServiceEvidence",requested);
        return false;
    }
    alive=(alive+1)%256; sequence=(sequence+1)%256;
    put(requested,"status",val("controllerAccepted")); emit("ServiceEvidence",parse(dump(requested)));
    // Independent simulated application endpoint produces its own response.
    if (command==7) serviceActive=true;
    if (command==9) {serviceActive=false; output=false;}
    bool executed=command!=8 || serviceActive;
    if (command==8 && executed) output=mask==1;
    auto responseCommand=command+(fault=="wrongCommand");
    auto responseSequence=(requestSequence+(fault=="wrongSequence"))%256;
    auto responseCursor=fault=="staleResponse" ? cursorBefore : ++wireCursor;
    auto responseEpoch=fault=="wrongEpoch" ? 2 : 1;
    bool matched=fault!="missingResponse" && responseCommand==command && responseSequence==requestSequence &&
        responseCursor>cursorBefore && responseEpoch==1;
    put(requested,"status",val(matched && executed?"matched":"unmatched"));
    if (fault!="missingResponse") put(requested,"response",obj({{"command",val(responseCommand)},{"sequence",val(responseSequence)},
        {"channelEpoch",dec(responseEpoch)},{"cursor",dec(responseCursor)},{"result",val(executed?"OK":"ERR")}}));
    r.evidence.Append(requested); emit("ServiceEvidence",requested);
    return matched && executed;
}
void Panel::finish(Run& r,std::string result,std::string reason,bool cleanup) {
    bool requested=false,confirmed=false;
    if (r.check==relay && cleanup && serviceActive) {
        requested=true;
        auto off=service(r,8);
        auto exit=service(r,9);
        confirmed=off && exit;
    }
    bool fixtureRevoked=fixture;
    fixture=false;
    output=false; serviceActive=false; // the independent virtual fixture removes stimulus
    r.active=false; r.result=std::move(result);
    r.cleanup=obj({{"reason",val(reason)},{"txStopped",val(true)},{"shutdownRequested",val(requested)},
        {"serviceConfirmed",val(confirmed)},{"physicalState",val(r.check==baseline?"notApplicable":"simulatedFixtureOff")},
        {"fixtureRevoked",val(fixtureRevoked)},{"simulated",val(true)}});
    state(r,"finished","cleanup");
}
void Panel::tick(U t) {
    clock=t;
    if (!instances.empty() || run) refresh();
    if (!run || !run->active) return;
    auto& r=*run;
    if (clock>=r.deadline || signalFault=="gap" || signalFault=="invalidActual" ||
        (signalFault=="stale" && clock-lastSample>200*ms)) {
        auto reason=clock>=r.deadline?"DeadlineExpired":signalFault=="gap"?"DataGap":signalFault=="stale"?"StaleSamples":"InvalidActual";
        finish(r,"ABORTED",reason,true); return;
    }
    if (r.state=="waitingOperator") return;
    if (r.check==baseline && clock>=r.due) {
        auto fresh=[&](std::string const& signal) { return values.contains(signal) && uint_string(values.at(signal),"rxSeq")>r.startCursor; };
        for (auto name:{"BMS_Status.RuntimeSeconds","BMS_Status.PorState_n","BMS_Status.ScLatched","BMS_Status.DangerVoltage",
            "BMS_SafetyDiag.SchedulerHealthy","BMS_SafetyDiag.WatchdogFeedEnabled","BMS_Analog.Vdda"})
            if (!fresh(name)) return;
        auto vdda=values.at("BMS_Analog.Vdda");
        auto safe=!output && num(values.at("BMS_Status.DangerVoltage"),"value")==0 &&
            num(values.at("BMS_SafetyDiag.SchedulerHealthy"),"value")==1 &&
            num(vdda,"value")>=3.15 && num(vdda,"value")<=3.45;
        r.evidence.Append(obj({{"source",val("virtual-fixture")},{"simulated",val(true)},{"lvCurrentA",val(0.083)},
            {"vddaV",get(vdda,"value")},{"allOutputsOff",val(!output)},{"frameRef",obj({{"sessionId",val(session)},{"seq",get(vdda,"rxSeq")}})}}));
        finish(r,safe?"PASS":"FAIL","BaselineMeasured",false); return;
    }
    if (r.check!=relay) return;
    if (clock>=r.vcu) {
        emit("CheckEvidence",obj({{"runId",val(r.id)},{"source",val("virtual-vcu")},{"id",val(0x100)},
            {"alive",val(r.vcuAlive++%256)},{"timeNs",dec(clock)}}));
        r.vcu=clock+100*ms;
    }
    if (clock>=r.keepalive && serviceActive) {
        if (!service(r,7,0,true)) { finish(r,"ABORTED","KeepaliveUnconfirmed",true); return; }
        r.keepalive=clock+100*ms;
    }
    if (clock<r.due) return;
    if (r.step=="preflight") {
        if (!service(r,7)) { finish(r,"ABORTED","EnterUnconfirmed",true); return; }
        r.keepalive=clock+100*ms; r.due=clock+125*ms;
        state(r,"running","session"); return;
    }
    if (r.step=="session" || r.step=="observeOn") {
        auto mask=r.step=="session" ? 1u : 0u;
        if (!mask) {
            const auto& actual=values.at("BMS_Analog.AirNActualState");
            const auto& switched=values.at("BMS_Status.AirNSwitch");
            if (uint_string(actual,"rxSeq")<=r.startCursor || uint_string(switched,"rxSeq")<=r.startCursor ||
                num(actual,"value")!=1 || num(switched,"value")!=1) return;
            r.evidence.Append(obj({{"source",val("virtual-fixture")},{"simulated",val(true)},{"coilV",val(12.0)},
                {"airNActual",val("CLOSED")},{"frameRef",obj({{"sessionId",val(session)},{"seq",get(actual,"rxSeq")}})}}));
        }
        r.startCursor=wireCursor;
        if (!service(r,8,mask)) { finish(r,"ABORTED","SetUnconfirmed",true); return; }
        r.due=clock+(mask?110:55)*ms;
        state(r,"running",mask?"observeOn":"observeOff"); return;
    }
    if (r.step=="observeOff") {
        const auto& actual=values.at("BMS_Analog.AirNActualState");
        if (uint_string(actual,"rxSeq")<=r.startCursor || num(actual,"value")!=0) return;
        r.evidence.Append(obj({{"source",val("virtual-fixture")},{"simulated",val(true)},{"coilV",val(0)},
            {"airNActual",val("OPEN")},{"frameRef",obj({{"sessionId",val(session)},{"seq",get(actual,"rxSeq")}})}}));
        if (!service(r,9)) { finish(r,"ABORTED","ExitUnconfirmed",false); return; }
        finish(r,"PASS","RelayMeasured",false);
    }
}
O Panel::check_list(O const& instance) const {
    A rows;
    auto profile=str(instance,"profileId");
    for (auto const& [id,entry]:catalog) {
        bool compatible=false;
        for (auto const& p:array(entry,"profiles")) compatible|=narrow(p.GetString())==profile;
        bool planned=str(entry,"definitionStatus")=="planned";
        bool enabled=!planned && compatible && registered(id);
        rows.Append(obj({{"checkId",val(id)},{"title",get(entry,"title")},{"enabled",val(enabled)},{"planned",val(planned)},
            {"reason",val(planned?"Planned":!compatible?"ProfileMismatch":!registered(id)?"NoDemoHandler":"")}}));
    }
    return obj({{"checks",rows}});
}
void Panel::stop_all() {
    if (run && run->active) finish(*run,"ABORTED","StopAll",false);
}
O Panel::dispatch(std::string const& op,O const& a) {
    if (op=="panels.validate" || op=="panels.open") {
        auto document=has(a,"panelDocument") ? object(a,"panelDocument") : reference;
        auto result=validate(document);
        auto mode=str(a,"mode","demo"),profile=str(a,"profileId","PCB_LV");
        require(str(a,"panelId",str(document,"panelId"))==str(document,"panelId") &&
            integer(a,"panelRevision",integer(document,"panelRevision"))==integer(document,"panelRevision"),
            "Panel identity mismatch","StaleRevision");
        if (mode!="demo") {
            if (op=="panels.validate") {
                put(result,"valid",val(false)); put(result,"diagnostics",arr({val("BMS needs a qualified FD/BRS channel and pinned DBC")}));
                return result;
            }
            throw Error("UnsupportedCapability","Only the isolated BMS demo is available");
        }
        require(profile=="PCB_LV" || profile=="PCB_30V" || profile=="MONITOR","Profile is unavailable in demo");
        if (op=="panels.validate") return result;
        require(str(document,"panelId")==str(reference,"panelId") &&
            integer(document,"panelRevision")==integer(reference,"panelRevision") && signature(document)==signature(reference),
            "Only the bundled BMS demo has resolved bindings and handlers","CapabilityUnverified");
        require(instances.size()<32,"Panel instance limit reached","QueueFull");
        auto id="panel"+std::to_string(++nextInstance);
        auto instance=obj({{"panelInstanceId",val(id)},{"panelRevision",get(document,"panelRevision")},
            {"profileId",val(profile)},{"mode",val("demo")},{"simulated",val(true)},{"sessionId",val(session)},
            {"channelKey",val(channelKey)},{"dbcHash",val(dbcHash)},{"diagnostics",arr()},
            {"bindings",obj({{"channelAlias",val("bms-main")},{"databaseAlias",val("pack-controller")},
                {"frameFormat",val("canFd")},{"brs",val(true)},{"nominalBitrate",val(1000000)},{"dataBitrate",val(4000000)}})}});
        instances.emplace(id,instance);
        return instance;
    }
    if (op=="fixture.status") return obj({{"id",val("virtual-lv-fixture")},{"approved",val(fixture)},
        {"simulated",val(true)},{"independentStop",val(true)}});
    if (op=="sim.bmsFault") {
        auto fault=str(a,"fault");
        if (fault=="clear" || fault=="stale" || fault=="gap" || fault=="invalidActual" || fault=="incoherentPages") {
            signalFault=fault=="clear"?"":fault;
            if (fault=="clear") serviceFault.clear();
            if (fault=="gap") emit("Gap",obj({{"channelKey",val(channelKey)},{"layer",val("virtualBms")},
                {"reason",val("InjectedMissingTelemetry")},{"channelEpoch",dec(1)}}));
        } else {
            require(fault=="outcomeUnknown" || fault=="rejected" || fault=="wrongCommand" || fault=="wrongSequence" ||
                fault=="wrongEpoch" || fault=="staleResponse" || fault=="missingResponse","Unknown BMS fault");
            serviceFault=fault;
        }
        return obj({{"fault",val(fault)}});
    }
    if (op=="checks.status" || op=="checks.result" || op=="checks.respond" || op=="checks.stop") {
        auto id=str(a,"runId");
        require(history.contains(id),"Unknown check run","HistoryExpired");
        if (op=="checks.status" || op=="checks.result") return history.at(id);
        if (op=="checks.stop") {
            if (run && run->id==id && run->active) finish(*run,"ABORTED",str(a,"reason","OperatorStop"),true);
            return history.at(id);
        }
        auto k=cache_key(a), content=signature(a);
        if (responses.contains(k)) {
            require(responses.at(k).first==content,"clientKey already used for a different response");
            return responses.at(k).second;
        }
        require(run && run->id==id && run->active && run->state=="waitingOperator" &&
            str(a,"promptId")=="confirm-lv" && integer(a,"expectedStepRevision")==int(run->stepRevision),
            "Prompt is no longer current","StaleRevision");
        if (boolean(a,"value")) {
            run->evidence.Append(obj({{"source",val("operator")},{"evidenceRef",val(str(a,"evidenceRef","demo-confirm"))},{"simulated",val(true)}}));
            run->startCursor=wireCursor;
            run->due=clock+50*ms;
            state(*run,"running","boot");
        } else finish(*run,"ABORTED","OperatorDeclined",false);
        if (responses.size()>=256) responses.erase(responses.begin());
        responses.emplace(k,std::make_pair(content,history.at(id)));
        return history.at(id);
    }
    auto instanceId=str(a,"panelInstanceId");
    require(instances.contains(instanceId),"Unknown panel instance");
    auto instance=instances.at(instanceId);
    if (op=="signals.snapshot") {
        A selected, matrix;
        auto selections=array(a,"signals");
        if (selections.Size()==0) for (auto const& [name,_]:values) selections.Append(val(name));
        for (auto const& key:selections) {
            auto name=narrow(key.GetString());
            auto sample=values.contains(name)?parse(dump(values.at(name))):obj({{"signalId",val(name)},{"quality",val("UNBOUND")}});
            if (values.contains(name)) {
                if (signalFault=="gap") put(sample,"quality",val("GAP"));
                else if (clock-uint_string(sample,"measurementNs")>(name.starts_with("BMS_SafetyDiag.")?400:200)*ms) put(sample,"quality",val("STALE"));
                else if (signalFault=="invalidActual" && name=="BMS_Analog.AirNActualState") put(sample,"quality",val("INVALID"));
            }
            selected.Append(sample);
        }
        if (signalFault!="gap" && signalFault!="incoherentPages" && signalFault!="stale")
            for (unsigned i=0;i<6;++i) matrix.Append(obj({{"cell",val(i+1)},{"voltage",val(3.7+i*0.003)},
                {"temperature",val(24.0+i*0.3)},{"sampleCounter",dec(samples)},{"simulated",val(true)}}));
        return obj({{"samples",selected},{"snapshotCursor",dec(wireCursor)},{"timeNs",dec(clock)},
            {"matrix",matrix},{"matrixQuality",val(signalFault=="incoherentPages"?"INCOHERENT":signalFault=="gap"?"GAP":signalFault=="stale"?"STALE":"FRESH")},
            {"fixtureArmed",val(fixture)},{"activeRun",val(run && run->active ? run->id : "")},{"simulated",val(true)}});
    }
    if (op=="checks.list") return check_list(instance);
    if (op=="checks.validate" || op=="checks.start") {
        auto check=str(a,"checkId");
        auto rows=check_list(instance);
        J entry=nil();
        for (auto const& item:array(rows,"checks")) if (str(item.GetObject(),"checkId")==check) entry=item;
        require(entry.ValueType()==JsonValueType::Object,"Unknown check");
        if (op=="checks.validate") return entry.GetObject();
        auto k=cache_key(a),content=signature(a);
        if (starts.contains(k)) {
            require(starts.at(k).first==content,"clientKey already used for a different start");
            return starts.at(k).second;
        }
        require(integer(a,"panelRevision")==integer(instance,"panelRevision"),"Panel revision changed","StaleRevision");
        require(boolean(entry.GetObject(),"enabled"),"Check is planned, incompatible or has no demo handler","UnsupportedCapability");
        require(!run || !run->active,"An isolated BMS check is already running","ChannelBusy");
        require(signalFault.empty(),"Virtual telemetry or fixture is unavailable","CapabilityUnverified");
        auto id="b"+std::to_string(++nextRun);
        run=Run{id,instanceId,check,"preflight","preflight","NOT_RUN",clock,clock+5000*ms,clock,clock,wireCursor,1,arr(),obj(),true};
        fixture=check==relay;
        state(*run,check==baseline?"waitingOperator":"running",check==baseline?"setup":"preflight");
        auto result=verdict(*run);
        if (starts.size()>=256) starts.erase(starts.begin());
        if (history.size()>=256) history.erase(history.begin());
        starts.emplace(k,std::make_pair(content,result));
        return result;
    }
    throw Error("UnknownOperation","Unknown panel operation "+op);
}
}
