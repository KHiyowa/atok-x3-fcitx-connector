/* Reuse the existing headless context and socket fixture, not a desktop session. */
#define main existing_client_test_main
#include "test_client.cpp"
#undef main

static void asciiText(Bytes &out, const std::string &s)
{
    put(out, s.size());
    for (unsigned char c : s) { out.push_back(0); out.push_back(c); }
}
static void utf16Text(Bytes &out,const std::u16string &s)
{
    put(out,s.size());
    for(auto c:s) { out.push_back(c>>8);out.push_back(c); }
}
static std::string rawJsonField(const std::string &json,const std::string &key)
{
    const auto marker="\""+key+"\":";
    auto pos=json.find(marker);
    if(pos==std::string::npos)return {};
    pos+=marker.size();
    while(pos<json.size()&&(json[pos]==' '||json[pos]=='\t'))++pos;
    if(pos>=json.size())return {};
    if(json[pos]=='"') {
        const auto end=json.find('"',pos+1);
        return end==std::string::npos?std::string{}:json.substr(pos,end-pos+1);
    }
    auto end=pos;
    while(end<json.size()&&json[end]!=','&&json[end]!='}')++end;
    return json.substr(pos,end-pos);
}
static bool audioFixture=false;
static void syntheticAudio(int fd,const Bytes &q,const std::string &id)
{
    for(uint32_t offset=0;offset<4194304;offset+=65536) {
        auto p=integers({1});asciiText(p,id);
        put(p,17);put(p,17);put(p,4194304);put(p,offset);put(p,65536);
        p.resize(p.size()+65536,0);
        if(!offset){p[p.size()-65536]=0xff;p[p.size()-65535]=0xf3;p[p.size()-65534]=0x80;}
        writeBytes(fd,response(q,111,p));
    }
}
static void syntheticResources(Bytes &out,bool image,bool large=false)
{
    put(out,audioFixture&&!image?2:1);put(out,image?3:1);put(out,image?99:10);put(out,image?1:0);
    asciiText(out,image?"":"<EXT0A color=blue />");put(out,image?(large?98304:6):0);
    if(image)for(unsigned char c:std::string("GIF89a"))out.push_back(c);
    if(image&&large)out.insert(out.end(),98304-6,0);
    if(audioFixture&&!image) { put(out,3);put(out,17);put(out,17);asciiText(out,"");put(out,0); }
}
static bool hiddenEndFixture=false;
static uint32_t windowActionSequence=0;
static bool duplicateOpeningShowFixture=false;
static bool hiddenSpanFixture=false;
static bool correctionSpanFixture=false;
static bool correctionSpanResources=false;
static bool correctionSpanAudio=false;
static bool correctionAudioMissing=false;
static bool correctionAudioOtherId=false;
static bool correctionAudioMalformed=false;
static bool correctionSpanFailure=false;
static bool correctionSpanOldWorker=false;
static bool correctionSpanMismatch=false;
static bool correctionSpanWireMalformed=false;
static bool correctionSpanEState=false;
static bool correctionSpanSideEffect=false;
static bool correctionSpanOtherSession=false;
static bool escapeKeyObserved=false;
static bool correctionSpanHide=false;
static bool correctionSpanStale=false;
static bool correctionSpanFocus=false;
static bool correctionSpanFocusReturned=false;
static int hiddenSpanFailure=0;
static std::string hiddenIdentityMutation;
static Bytes hiddenCandidateSnapshot(uint32_t total,uint32_t ordinal,
                                    uint32_t pageCount,uint32_t pageOrdinal,
                                    uint32_t pageStart,
                                    const std::vector<std::string> &candidates,
                                    const std::vector<std::string> &comments)
{
    check(candidates.size()==pageCount && comments.size()==pageCount,
          "hidden candidate fixture dimensions");
    auto state=integers({1,0,total,ordinal,pageCount,pageOrdinal,pageStart,1});
    asciiText(state,"a");
    for(const auto &candidate:candidates) asciiText(state,candidate);
    put(state,1);put(state,0);
    for(const auto &comment:comments) asciiText(state,comment);
    return state;
}
static void mutateHiddenIdentity(Bytes &state)
{
    auto set=[&](size_t offset,uint32_t value) {
        check(offset+4<=state.size(),"hidden identity field bounds");
        state[offset]=uint8_t(value>>24);state[offset+1]=uint8_t(value>>16);
        state[offset+2]=uint8_t(value>>8);state[offset+3]=uint8_t(value);
    };
    if(hiddenIdentityMutation=="focus") set(0,0);
    else if(hiddenIdentityMutation=="ordinal")
        state=hiddenCandidateSnapshot(2,2,2,2,0,{"a","b"},
                                      {"ordinary-short-comment","second-comment"});
    else if(hiddenIdentityMutation=="page")
        state=hiddenCandidateSnapshot(2,2,1,1,1,{"b"},{"second-comment"});
    else if(hiddenIdentityMutation=="caret") set(28,0);
    else if(hiddenIdentityMutation=="preedit") { check(state.size()>37,"preedit bounds");state[37]='b'; }
    else if(hiddenIdentityMutation=="feedback") set(48,2);
}
static Bytes selectedDetailState(bool shown,uint32_t availabilityFlags=0,uint32_t windowActionKind=0)
{
    if(hiddenSpanFixture && shown) {
        // Native first-Space conversion: no lookup page has ever been sent.
        auto b=integers({1,0,0,0,0,0,0,correctionSpanFixture?5u:1u});
        if(correctionSpanFixture)utf16Text(b,u"漢字abc");
        else asciiText(b,"a");
        if(correctionSpanFixture) {
            put(b,5);for(unsigned v:{1,1,2,2,2})put(b,v);
        } else { put(b,1);put(b,1); }
        put(b,3);put(b,0);const unsigned actionCount=windowActionKind?
            (duplicateOpeningShowFixture&&windowActionKind==1?2u:1u):0u;put(b,actionCount);
        for(unsigned i=0;i<actionCount;++i) { put(b,0);put(b,++windowActionSequence);put(b,2);put(b,windowActionKind);put(b,1);asciiText(b,"electronic:1"); }
        return b;
    }
    auto b = integers({1, shown && !hiddenEndFixture ? 1u : 0u, shown ? 1u : 0u,
                       shown ? 1u : 0u, shown ? 1u : 0u,
                       shown ? 1u : 0u, 0, shown ? 1u : 0u});
    asciiText(b, shown ? "a" : "");
    if (shown) asciiText(b, "a");
    put(b, shown ? 1 : 0);
    if (shown) put(b, 0);
    if (shown) asciiText(b, "ordinary-short-comment");
    put(b,3);put(b,shown?1:0);
    if(shown)put(b,shown && availabilityFlags && !hiddenEndFixture?availabilityFlags:0);
    const unsigned actionCount=windowActionKind?
        (duplicateOpeningShowFixture&&windowActionKind==1?2u:1u):0u;put(b,actionCount);
    for(unsigned i=0;i<actionCount;++i) { put(b,0);put(b,++windowActionSequence);put(b,2);put(b,windowActionKind);put(b,1);asciiText(b,"electronic:1"); }
    return b;
}
static int helperCapture()
{
    if (std::getenv("ATOK_TEST_DETAIL_CRASH")) return 0;
    if (const char *marker=std::getenv("ATOK_TEST_DETAIL_STARTS")) {
        int starts=open(marker,O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600);
        if(starts>=0) {
            const auto written=write(starts,"S",1);
            (void)written;
            close(starts);
        }
    }
    int fd = open(std::getenv("ATOK_TEST_DETAIL_CAPTURE"), O_WRONLY|O_APPEND|O_CLOEXEC);
    if (fd < 0) return 2;
    char data[4096];
    std::string pending;
    bool navigationSent=false;
    bool navigationChainSecondSent=false;
    std::string navigationChainPending;
    bool navigationSecondSent=false;
    bool insertSent=false;
    std::string insertPending;
    std::string homePending;
    bool homeLinkAckSent=false,homeReplayFollowupSent=false;
    std::string sameIdRootToken,sameIdRootPage,sameIdRootRevision;
    std::string sameIdFirstResultPage,sameIdFirstResultRevision,sameIdFirstIdentity;
    bool sameIdSecondSent=false,sameIdThirdSent=false;
    std::string homeOldToken,homeOldIdentity,homeOldPage,homeOldRevision;
    std::string lateRootPending;
    bool lateRootInitialSent=false,lateRootResultAckSent=false;
    std::string lateRootToken,lateRootSession,lateRootContext,lateRootGeneration,lateRootOrdinal;
    std::string lateRootActiveId,lateRootOtherId,lateRootRootBase;
    for (;;) {
        auto n = read(STDIN_FILENO, data, sizeof(data));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (write(fd, data, n) != n) { close(fd); return 3; }
        if(std::getenv("ATOK_TEST_DETAIL_INSERT")&&!insertSent) {
            insertPending.append(data,n);
            while(insertPending.size()>=4) {
                const auto length=u32(reinterpret_cast<const uint8_t *>(insertPending.data()));
                if(length==0||length>262144)return 4;
                if(insertPending.size()<std::size_t(length)+4)break;
                const auto json=insertPending.substr(4,length);
                insertPending.erase(0,std::size_t(length)+4);
                const char *insertMode=std::getenv("ATOK_TEST_DETAIL_INSERT_MODE");
                const bool afterSpanNavigation=insertMode &&
                    std::string(insertMode)=="--end-hidden-span-correction-insert-after-navigation";
                if((afterSpanNavigation
                        ? json.find("\"action\":\"navigation\"")==std::string::npos
                        : json.find("\"action\":\"display\"")==std::string::npos||
                          json.find("\"insertCapability\":1")==std::string::npos))continue;
                const auto identityStart=json.find("\"identity\":{");
                if(identityStart==std::string::npos)return 5;
                const auto identityEnd=json.find('}',identityStart);
                if(identityEnd==std::string::npos)return 6;
                const auto identity=json.substr(identityStart,identityEnd-identityStart+1);
                const auto token=rawJsonField(json,"token");
                const auto session=rawJsonField(identity,"session");
                const auto context=rawJsonField(identity,"contextGeneration");
                const auto generation=rawJsonField(identity,"compositionGeneration");
                const auto ordinal=rawJsonField(identity,"ordinal");
                if(token.empty()||session.empty()||context.empty()||generation.empty()||
                   ordinal.empty())return 7;
                const bool spanTarget=insertMode &&
                    (std::string(insertMode)=="--end-hidden-span-insert-confirm" ||
                     std::string(insertMode)=="--end-hidden-span-correction-insert-confirm" ||
                     std::string(insertMode)=="--end-hidden-span-correction-insert-active-tab-stale");
                const auto activeId=afterSpanNavigation ? std::string("electronic:1") : spanTarget
                    ? (std::string(insertMode)=="--end-hidden-span-insert-confirm"
                        ? std::string("electronic:1") : std::string("span-only:1"))
                    : std::string("electronic:0");
                std::vector<std::string> ids;
                for(std::size_t pos=0;(pos=json.find("\"id\":\"",pos))!=std::string::npos;) {
                    pos+=6;
                    const auto end=json.find('"',pos);
                    if(end==std::string::npos)break;
                    ids.push_back(json.substr(pos,end-pos));
                    pos=end+1;
                }
                const auto activeIt=std::find(ids.begin(),ids.end(),activeId);
                const auto activeTab=afterSpanNavigation ? 1u :
                    activeIt==ids.end() ? ids.size() :
                    static_cast<std::size_t>(activeIt-ids.begin());
                if(activeTab>=11)return 10;
                const std::string displayToken=token.size()>=2 ? token.substr(1,token.size()-2) : std::string{};
                const std::string requestToken=insertMode && std::string(insertMode)=="--insert-confirm-stale-request"
                    ? "stale-request-nonce" : displayToken+"-insert-1";
                const auto sentTab=insertMode &&
                    std::string(insertMode)=="--end-hidden-span-correction-insert-active-tab-stale"
                        ? (activeTab==0 ? 1u : 0u) : static_cast<unsigned>(activeTab);
                const std::string action="{\"version\":1,\"action\":\"insert\",\"token\":"+
                    (insertMode && std::string(insertMode)=="--insert-confirm-stale-display"
                    ? std::string("\"stale-display-token\"") : token)+
                    ",\"requestToken\":\""+requestToken+"\",\"identity\":{\"session\":"+session+
                    ",\"contextGeneration\":"+context+",\"compositionGeneration\":"+generation+
                    ",\"ordinal\":"+ordinal+",\"activeTab\":"+std::to_string(sentTab)+
                    ",\"dictionaryId\":\""+activeId+
                    "\",\"targetKind\":\""+((spanTarget||afterSpanNavigation)?"span":"candidate")+"\"},"
                    "\"text\":\"insert text\"}";
                Bytes framed;
                if(afterSpanNavigation) {
                    const auto request=rawJsonField(json,"requestToken");
                    const auto page=rawJsonField(json,"pageToken");
                    const auto marker=json.find("\"revision\":");
                    const auto revisionStart=marker==std::string::npos?marker:marker+11;
                    const auto revisionEnd=revisionStart==std::string::npos?revisionStart:
                        json.find_first_not_of("0123456789",revisionStart);
                    const auto revision=revisionStart==std::string::npos?std::string{}:
                        json.substr(revisionStart,revisionEnd==std::string::npos?
                            std::string::npos:revisionEnd-revisionStart);
                    auto appliedIdentity=identity;
                    const std::string sourceId="\"dictionaryId\":\"span-only:1\"";
                    const auto sourcePos=appliedIdentity.find(sourceId);
                    if(sourcePos!=std::string::npos)
                        appliedIdentity.replace(sourcePos,sourceId.size(),"\"dictionaryId\":\"electronic:1\"");
                    const auto ack=std::string("{\"version\":1,\"action\":\"navigation-applied\",\"token\":")+
                        token+",\"requestToken\":"+request+",\"pageToken\":"+page+
                        ",\"revision\":"+revision+","+appliedIdentity+",\"word\":"+
                        rawJsonField(json,"word")+"}";
                    put(framed,ack.size());framed.insert(framed.end(),ack.begin(),ack.end());
                    check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                          static_cast<ssize_t>(framed.size()),"acknowledge linked tab before insert");
                    usleep(150000);
                    framed.clear();
                }
                put(framed,action.size());framed.insert(framed.end(),action.begin(),action.end());
                usleep(150000);
                if(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)!=static_cast<ssize_t>(framed.size()))return 8;
                if(insertMode && std::string(insertMode)=="--insert-confirm-double" &&
                   send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)!=static_cast<ssize_t>(framed.size()))
                    return 8;
                if(const char *marker=std::getenv("ATOK_TEST_DETAIL_INSERT_SENT")) {
                    int markerFd=open(marker,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
                    if(markerFd<0||write(markerFd,"I",1)!=1)return 9;
                    close(markerFd);
                }
                insertSent=true;
                break;
            }
        }
        if((std::getenv("ATOK_TEST_DETAIL_NAVIGATION_CHAIN") ||
            std::getenv("ATOK_TEST_DETAIL_NAVIGATION_MISS_CHAIN"))&&!navigationChainSecondSent) {
            navigationChainPending.append(data,n);
            while(navigationChainPending.size()>=4) {
                const auto length=u32(reinterpret_cast<const uint8_t *>(navigationChainPending.data()));
                if(navigationChainPending.size()<length+4)break;
                const auto json=navigationChainPending.substr(4,length);
                navigationChainPending.erase(0,length+4);
                if(json.find("\"action\":\"navigation\"")==std::string::npos ||
                   (std::getenv("ATOK_TEST_DETAIL_NAVIGATION_MISS_CHAIN")
                        ? json.find("\"miss\":true")==std::string::npos
                        : json.find("\"id\":\"electronic:1\"")==std::string::npos))continue;
                const auto identityBegin=json.find("\"identity\":{");
                const auto identityEnd=json.find('}',identityBegin);
                check(identityBegin!=std::string::npos&&identityEnd!=std::string::npos,
                      "resolved navigation identity");
                auto identity=json.substr(identityBegin,identityEnd-identityBegin+1);
                const std::string oldSource="\"dictionaryId\":\"electronic:0\"";
                const auto source=identity.find(oldSource);
                check(source!=std::string::npos,"first result echoes electronic:0 source");
                identity.replace(source,oldSource.size(),"\"dictionaryId\":\"electronic:1\"");
                const auto tokenBegin=json.find("\"token\":\"")+9;
                const auto tokenEnd=json.find('"',tokenBegin);
                check(tokenBegin>=9&&tokenEnd!=std::string::npos,"navigation chain display token");
                const auto action=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                    json.substr(tokenBegin,tokenEnd-tokenBegin)+
                    "\",\"requestToken\":\"fixture-chain-2\","+identity+",\"word\":\"next\"}";
                Bytes framed;put(framed,action.size());framed.insert(framed.end(),action.begin(),action.end());
                check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                      static_cast<ssize_t>(framed.size()),"second explicit navigation action");
                if(const char *marker=std::getenv("ATOK_TEST_DETAIL_CHAIN_ACTION_MARKER")) {
                    int actionFd=open(marker,O_WRONLY|O_APPEND|O_CLOEXEC);
                    check(actionFd>=0&&write(actionFd,"N",1)==1,"record explicit second navigation click");
                    close(actionFd);
                }
                navigationChainSecondSent=true;
            }
        }
        if(std::getenv("ATOK_TEST_DETAIL_NAVIGATION")&&!navigationSent) {
            pending.append(data,n);
            while(pending.size()>=4) {
                auto length=u32(reinterpret_cast<const uint8_t *>(pending.data()));
                if(pending.size()<length+4)break;
                auto json=pending.substr(4,length);pending.erase(0,length+4);
                if(json.find("dictionary-body-A")==std::string::npos)continue;
                auto begin=json.find("\"identity\":{");auto end=json.find('}',begin);
                auto tokenBegin=json.find("\"token\":\"")+9;auto tokenEnd=json.find('"',tokenBegin);
                check(begin!=std::string::npos&&end!=std::string::npos,"helper identity");
                auto identity=json.substr(begin,end-begin+1);
                auto id=identity.find("\"dictionaryId\":\"homonym\"");check(id!=std::string::npos,"helper homonym identity");
                identity.replace(id,24,"\"dictionaryId\":\"electronic:0\"");
                auto action=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                    json.substr(tokenBegin,tokenEnd-tokenBegin)+"\",\"requestToken\":\"fixture-1\","+
                    identity+",\"word\":\""+
                    (std::getenv("ATOK_TEST_DETAIL_CLASSIFICATION_WORD")
                        ?std::getenv("ATOK_TEST_DETAIL_CLASSIFICATION_WORD"):"紀　 ")+"\"}";
                auto obsolete=action;auto ordinal=obsolete.find("\"ordinal\":1");
                check(ordinal!=std::string::npos,"helper selected ordinal");
                obsolete.replace(ordinal,11,"\"ordinal\":2");
                Bytes oldFrame;put(oldFrame,obsolete.size());oldFrame.insert(oldFrame.end(),obsolete.begin(),obsolete.end());
                check(send(STDIN_FILENO,oldFrame.data(),oldFrame.size(),MSG_NOSIGNAL)==static_cast<ssize_t>(oldFrame.size()),
                      "helper obsolete action write");
                Bytes framed;put(framed,action.size());framed.insert(framed.end(),action.begin(),action.end());
                // Fragment the reverse frame to exercise the nonblocking reader.
                for(auto byte:framed)check(send(STDIN_FILENO,&byte,1,MSG_NOSIGNAL)==1,"helper action write");
                navigationSent=true;
            }
        }
        if((std::getenv("ATOK_TEST_DETAIL_SCHEMA2_NAVIGATION") ||
            std::getenv("ATOK_TEST_DETAIL_SCHEMA1_CANCEL") ||
            std::getenv("ATOK_TEST_DETAIL_Q22_NAVIGATION"))&&!navigationSent) {
            pending.append(data,n);
            while(pending.size()>=4) {
                auto length=u32(reinterpret_cast<const uint8_t *>(pending.data()));
                if(pending.size()<length+4)break;
                auto json=pending.substr(4,length);pending.erase(0,length+4);
                const bool schema1=std::getenv("ATOK_TEST_DETAIL_SCHEMA1_CANCEL");
                const bool q22=std::getenv("ATOK_TEST_DETAIL_Q22_NAVIGATION");
                const bool q22Gap=std::getenv("ATOK_TEST_DETAIL_Q22_GAP");
                if(json.find(q22Gap ? "\"id\":\"electronic:2\"" :
                             (schema1||q22) ? "\"id\":\"electronic:1\"" :
                                             "\"id\":\"span-only:1\"")==std::string::npos)continue;
                auto identityBegin=json.find("\"identity\":{");
                auto identityEnd=json.find('}',identityBegin);
                auto tokenBegin=json.find("\"token\":\"")+9;
                auto tokenEnd=json.find('"',tokenBegin);
                check(identityBegin!=std::string::npos&&identityEnd!=std::string::npos&&
                      tokenBegin>=9&&tokenEnd!=std::string::npos,"schema2 helper identity");
                auto identity=json.substr(identityBegin,identityEnd-identityBegin+1);
                if(std::getenv("ATOK_TEST_DETAIL_NONROOT_NAVIGATION")) {
                    auto pos=identity.find("span-only:1");
                    check(pos!=std::string::npos,"selected identity for nonroot test");
                    identity.replace(pos,11,"span-only:0");
                }
                const bool supersede=std::getenv("ATOK_TEST_DETAIL_SUPERSEDE_LINK")!=nullptr;
                auto field=[&](const char *name) {
                    const auto marker=std::string("\"")+name+"\":\"";
                    const auto begin=json.find(marker);
                    if(begin==std::string::npos)return std::string{};
                    const auto value=begin+marker.size(),end=json.find('"',value);
                    return end==std::string::npos?std::string{}:json.substr(value,end-value);
                };
                auto number=[&](const char *name) {
                    const auto marker=std::string("\"")+name+"\":";
                    const auto begin=json.find(marker);
                    if(begin==std::string::npos)return std::string{};
                    const auto value=begin+marker.size(),end=json.find_first_not_of("0123456789",value);
                    return json.substr(value,end==std::string::npos?std::string::npos:end-value);
                };
                const auto pageToken=field("pageToken"),revision=number("revision");
                check(!pageToken.empty()&&!revision.empty(),"span display requires page apply token");
                const auto idMarker=identity.find("\"dictionaryId\":\"");
                check(idMarker!=std::string::npos,"span source identity dictionary id");
                const auto idStart=idMarker+std::strlen("\"dictionaryId\":\"");
                const auto idEnd=identity.find('"',idStart);
                check(idEnd!=std::string::npos,"span source identity dictionary id end");
                const auto sourcePageToken=pageToken+":"+identity.substr(idStart,idEnd-idStart);
                auto applied=std::string("{\"version\":1,\"action\":\"navigation-applied\",\"token\":\"")+
                    json.substr(tokenBegin,tokenEnd-tokenBegin)+"\",\"requestToken\":\"root\",\"pageToken\":\""+
                    (std::getenv("ATOK_TEST_DETAIL_BAD_ROOT_ACK")?sourcePageToken+"-stale":sourcePageToken)+
                    "\",\"revision\":"+revision+","+identity+",\"word\":\"\"}";
                Bytes framed;put(framed,applied.size());framed.insert(framed.end(),applied.begin(),applied.end());
                if(std::getenv("ATOK_TEST_DETAIL_SAME_ID_TABS")) {
                    const std::string rootId="\"dictionaryId\":\"span-only:1\"";
                    auto siblingIdentity=identity;
                    const auto siblingPos=siblingIdentity.find(rootId);
                    check(siblingPos!=std::string::npos,"sibling root tab identity");
                    siblingIdentity.replace(siblingPos,rootId.size(),"\"dictionaryId\":\"span-only:0\"");
                    const auto siblingPage=pageToken+":span-only:0";
                    const auto siblingAck=std::string("{\"version\":1,\"action\":\"navigation-applied\",\"token\":\"")+
                        json.substr(tokenBegin,tokenEnd-tokenBegin)+"\",\"requestToken\":\"root\",\"pageToken\":\""+
                        siblingPage+"\",\"revision\":"+revision+","+siblingIdentity+",\"word\":\"\"}";
                    put(framed,siblingAck.size());framed.insert(framed.end(),siblingAck.begin(),siblingAck.end());
                    sameIdRootToken=json.substr(tokenBegin,tokenEnd-tokenBegin);
                    sameIdRootPage=siblingPage;
                    sameIdRootRevision=revision;
                }
                const bool legacy=std::getenv("ATOK_TEST_DETAIL_LEGACY_VIEWER")!=nullptr;
                auto action=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                    json.substr(tokenBegin,tokenEnd-tokenBegin)+"\",\"requestToken\":\""+
                    (q22?"q22-link":supersede?"supersede-old":"schema2-link")+"\","+
                    identity+(legacy?"":",\"pageToken\":\""+sourcePageToken+"\",\"revision\":"+revision)+",\"word\":\""+
                    (std::getenv("ATOK_TEST_DETAIL_BAD_SPAN_WORD")?"bad*word":"linked-word")+"\"}";
                Bytes actionFrame;put(actionFrame,action.size());actionFrame.insert(actionFrame.end(),action.begin(),action.end());
                if(std::getenv("ATOK_TEST_DETAIL_LATE_ROOT_ACK")) {
                    framed=std::move(actionFrame);
                    put(framed,applied.size());framed.insert(framed.end(),applied.begin(),applied.end());
                } else if(!std::getenv("ATOK_TEST_DETAIL_NO_ROOT_ACK") && !legacy) {
                    framed.insert(framed.end(),actionFrame.begin(),actionFrame.end());
                } else framed=std::move(actionFrame);
                if(supersede) {
                     auto second=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                         json.substr(tokenBegin,tokenEnd-tokenBegin)+
                          "\",\"requestToken\":\"supersede-new\","+identity+",\"pageToken\":\""+
                          sourcePageToken+"\",\"revision\":"+revision+",\"word\":\"second-word\"}";
                    put(framed,second.size());framed.insert(framed.end(),second.begin(),second.end());
                }
                check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==static_cast<ssize_t>(framed.size()),
                      "schema2 span-only link write");
                navigationSent=true;
            }
        }
        if(std::getenv("ATOK_TEST_DETAIL_Q22_LATE_ROOT_TAB")) {
            lateRootPending.append(data,n);
            while(lateRootPending.size()>=4) {
                const auto length=u32(reinterpret_cast<const uint8_t *>(lateRootPending.data()));
                if(!length||length>262144)return 14;
                if(lateRootPending.size()<std::size_t(length)+4)break;
                const auto json=lateRootPending.substr(4,length);
                lateRootPending.erase(0,std::size_t(length)+4);
                auto str=[&](const std::string &source,const char *name) {
                    const auto marker=std::string("\"")+name+"\":\"";
                    const auto begin=source.find(marker);
                    if(begin==std::string::npos)return std::string{};
                    const auto value=begin+marker.size(),end=source.find('"',value);
                    return end==std::string::npos?std::string{}:source.substr(value,end-value);
                };
                auto number=[&](const std::string &source,const char *name) {
                    const auto marker=std::string("\"")+name+"\":";
                    const auto begin=source.find(marker);
                    if(begin==std::string::npos)return std::string{};
                    const auto value=begin+marker.size(),end=source.find_first_not_of("0123456789",value);
                    return source.substr(value,end==std::string::npos?std::string::npos:end-value);
                };
                auto identityOf=[&](const std::string &source) {
                    const auto begin=source.find("\"identity\":{");
                    const auto end=begin==std::string::npos?std::string::npos:source.find('}',begin);
                    return begin==std::string::npos||end==std::string::npos
                        ? std::string{} : source.substr(begin,end-begin+1);
                };
                if(!lateRootInitialSent) {
                    if(json.find("\"action\":\"display\"")==std::string::npos ||
                       json.find("\"id\":\"electronic:0\"")==std::string::npos ||
                       json.find("\"id\":\"electronic:1\"")==std::string::npos) continue;
                    const auto identity=identityOf(json);
                    check(!identity.empty(),"late root initial identity");
                    lateRootToken=str(json,"token");
                    lateRootSession=number(identity,"session");
                    lateRootContext=number(identity,"contextGeneration");
                    lateRootGeneration=number(identity,"compositionGeneration");
                    lateRootOrdinal=number(identity,"ordinal");
                    lateRootActiveId=str(identity,"dictionaryId");
                    check(!lateRootToken.empty()&&!lateRootSession.empty()&&!lateRootContext.empty()&&
                          !lateRootGeneration.empty()&&!lateRootOrdinal.empty()&&
                          (lateRootActiveId=="electronic:0"||lateRootActiveId=="electronic:1"),
                          "late root initial q22 identity fields");
                    lateRootOtherId=lateRootActiveId=="electronic:0"?"electronic:1":"electronic:0";
                    lateRootRootBase="span-page-"+lateRootSession+"-"+lateRootContext+"-"+lateRootGeneration;
                    const auto ack="{\"version\":1,\"action\":\"navigation-applied\",\"token\":\""+lateRootToken+
                        "\",\"requestToken\":\"root\",\"pageToken\":\""+lateRootRootBase+":"+lateRootActiveId+
                        "\",\"revision\":"+lateRootGeneration+",\"identity\":{\"session\":"+lateRootSession+
                        ",\"contextGeneration\":"+lateRootContext+",\"compositionGeneration\":"+lateRootGeneration+
                        ",\"ordinal\":"+lateRootOrdinal+",\"dictionaryId\":\""+lateRootActiveId+
                        "\",\"targetKind\":\"span\"},\"word\":\"\"}";
                    const auto nav="{\"version\":1,\"action\":\"navigate\",\"token\":\""+lateRootToken+
                        "\",\"requestToken\":\"late-root-first\",\"identity\":{\"session\":"+lateRootSession+
                        ",\"contextGeneration\":"+lateRootContext+",\"compositionGeneration\":"+lateRootGeneration+
                        ",\"ordinal\":"+lateRootOrdinal+",\"dictionaryId\":\""+lateRootActiveId+
                        "\",\"targetKind\":\"span\"},\"pageToken\":\""+lateRootRootBase+":"+lateRootActiveId+
                        "\",\"revision\":"+lateRootGeneration+",\"word\":\"linked-word\"}";
                    Bytes framed;put(framed,ack.size());framed.insert(framed.end(),ack.begin(),ack.end());
                    put(framed,nav.size());framed.insert(framed.end(),nav.begin(),nav.end());
                    check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                          static_cast<ssize_t>(framed.size()),"late root active receipt and traversal write");
                    lateRootInitialSent=true;
                } else if(!lateRootResultAckSent &&
                          json.find("\"action\":\"navigation\"")!=std::string::npos &&
                          json.find("\"body\":\"span-linked-body\"")!=std::string::npos) {
                    const auto identity=identityOf(json);
                    check(!identity.empty(),"late root linked identity");
                    const auto token=str(json,"token"),request=str(json,"requestToken"),
                        page=str(json,"pageToken"),revision=number(json,"revision"),word=str(json,"word");
                    check(!token.empty()&&!request.empty()&&!page.empty()&&!revision.empty()&&!word.empty(),
                          "late root linked receipt fields");
                    auto appliedFrame=[&](const std::string &requestToken,const std::string &pageToken,
                                          const std::string &dictionaryId,const std::string &appliedWord,
                                          const std::string &appliedRevision) {
                        return "{\"version\":1,\"action\":\"navigation-applied\",\"token\":\""+token+
                            "\",\"requestToken\":\""+requestToken+"\",\"pageToken\":\""+pageToken+
                            "\",\"revision\":"+appliedRevision+",\"identity\":{\"session\":"+lateRootSession+
                            ",\"contextGeneration\":"+lateRootContext+",\"compositionGeneration\":"+lateRootGeneration+
                            ",\"ordinal\":"+lateRootOrdinal+",\"dictionaryId\":\""+dictionaryId+
                            "\",\"targetKind\":\"span\"},\"word\":\""+appliedWord+"\"}";
                    };
                    auto navFrame=[&](const std::string &requestToken,const std::string &pageToken,
                                      const std::string &dictionaryId,const std::string &navWord,
                                      const std::string &navRevision) {
                        return "{\"version\":1,\"action\":\"navigate\",\"token\":\""+token+
                            "\",\"requestToken\":\""+requestToken+"\",\"identity\":{\"session\":"+lateRootSession+
                            ",\"contextGeneration\":"+lateRootContext+",\"compositionGeneration\":"+lateRootGeneration+
                            ",\"ordinal\":"+lateRootOrdinal+",\"dictionaryId\":\""+dictionaryId+
                            "\",\"targetKind\":\"span\"},\"pageToken\":\""+pageToken+
                            "\",\"revision\":"+navRevision+",\"word\":\""+navWord+"\"}";
                    };
                    const auto ack=appliedFrame(request,page,lateRootOtherId,word,revision);
                    const auto otherPage=lateRootRootBase+":"+lateRootOtherId;
                    const auto activePage=lateRootRootBase+":"+lateRootActiveId;
                    const auto otherAck=appliedFrame("root",otherPage,lateRootOtherId,{},lateRootGeneration);
                    const auto staleAck=appliedFrame("root",activePage,lateRootActiveId,{},lateRootGeneration);
                    const auto staleNav=navFrame("late-root-stale",activePage,lateRootActiveId,
                                                 "stale-root-word",lateRootGeneration);
                    const auto otherNav=navFrame("late-root-second",otherPage,lateRootOtherId,
                                                 "late-root-second-word",lateRootGeneration);
                    Bytes framed;
                    for(const auto *frame:{&ack,&otherAck,&staleAck,&staleNav,&otherNav}) {
                        put(framed,frame->size());framed.insert(framed.end(),frame->begin(),frame->end());
                    }
                    check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                          static_cast<ssize_t>(framed.size()),
                          "late root apply, stale rejection and first-visit traversal write");
                    lateRootResultAckSent=true;
                }
            }
        }
        if((std::getenv("ATOK_TEST_DETAIL_SCHEMA2_MULTIHOP") ||
            std::getenv("ATOK_TEST_DETAIL_LEGACY_VIEWER")) && navigationSent &&
           !navigationSecondSent) {
            pending.append(data,n);
            while(pending.size()>=4) {
                auto length=u32(reinterpret_cast<const uint8_t *>(pending.data()));
                if(pending.size()<length+4)break;
                 auto json=pending.substr(4,length);pending.erase(0,length+4);
                 if(json.find("\"action\":\"navigation\"")==std::string::npos ||
                    json.find("\"id\":\"electronic:1\"")==std::string::npos)continue;
                 auto value=[&](const char *key) {
                     const auto marker=std::string("\"")+key+"\":\"";
                     const auto begin=json.find(marker);
                     if(begin==std::string::npos)return std::string{};
                     const auto pos=begin+marker.size(),end=json.find('"',pos);
                     return end==std::string::npos?std::string{}:json.substr(pos,end-pos);
                 };
                 auto numeric=[&](const char *key) {
                     const auto marker=std::string("\"")+key+"\":";
                     const auto begin=json.find(marker);
                     if(begin==std::string::npos)return std::string{};
                     const auto pos=begin+marker.size(),end=json.find_first_not_of("0123456789",pos);
                     return json.substr(pos,end==std::string::npos?std::string::npos:end-pos);
                 };
                 auto identityBegin=json.find("\"identity\":{");
                auto identityEnd=json.find('}',identityBegin);
                auto tokenBegin=json.find("\"token\":\"")+9;
                auto tokenEnd=json.find('"',tokenBegin);
                check(identityBegin!=std::string::npos&&identityEnd!=std::string::npos&&
                      tokenBegin>=9&&tokenEnd!=std::string::npos,"multihop result identity");
                 auto identity=json.substr(identityBegin,identityEnd-identityBegin+1);
                  const bool legacy=std::getenv("ATOK_TEST_DETAIL_LEGACY_VIEWER")!=nullptr;
                  if(!legacy) {
                      const std::string oldSource="\"dictionaryId\":\"span-only:1\"";
                      auto source=identity.find(oldSource);
                      check(source!=std::string::npos,"viewer retains the source-tab identity");
                      identity.replace(source,oldSource.size(),"\"dictionaryId\":\"electronic:1\"");
                  }
                  const auto resultPage=value("pageToken"),resultRevision=numeric("revision");
                  const auto resultRequest=value("requestToken"),resultWord=value("word");
                  if(!legacy) {
                      check(!resultPage.empty()&&!resultRevision.empty()&&!resultRequest.empty(),
                            "navigation hit carries viewer-application receipt");
                      auto applied=std::string("{\"version\":1,\"action\":\"navigation-applied\",\"token\":\"")+
                          json.substr(tokenBegin,tokenEnd-tokenBegin)+"\",\"requestToken\":\""+resultRequest+
                          "\",\"pageToken\":\""+resultPage+"\",\"revision\":"+resultRevision+","+
                          identity+",\"word\":\""+resultWord+"\"}";
                      Bytes ack;put(ack,applied.size());ack.insert(ack.end(),applied.begin(),applied.end());
                      check(send(STDIN_FILENO,ack.data(),ack.size(),MSG_NOSIGNAL)==static_cast<ssize_t>(ack.size()),
                            "explicit navigation apply acknowledgement");
                  }
                  auto action=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                      json.substr(tokenBegin,tokenEnd-tokenBegin)+"\",\"requestToken\":\""+
                      (legacy?"legacy-root-repeat":"schema2-two-hop")+"\","+
                      identity+(legacy?"":",\"pageToken\":\""+resultPage+"\",\"revision\":"+resultRevision)+
                      ",\"word\":\""+(legacy?"root-again":"second-word")+"\"}";
                 Bytes framed;put(framed,action.size());framed.insert(framed.end(),action.begin(),action.end());
                 check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==static_cast<ssize_t>(framed.size()),
                      "schema2 second-hop link write");
                navigationSecondSent=true;
            }
        }
        if(std::getenv("ATOK_TEST_DETAIL_HOME_RETURN")) {
            homePending.append(data,n);
            while(homePending.size()>=4) {
                const auto length=u32(reinterpret_cast<const uint8_t *>(homePending.data()));
                if(!length||length>262144)return 11;
                if(homePending.size()<std::size_t(length)+4)break;
                const auto json=homePending.substr(4,length);
                homePending.erase(0,std::size_t(length)+4);
                auto field=[&](const std::string &source,const char *name) {
                    const auto marker=std::string("\"")+name+"\":\"";
                    const auto begin=source.find(marker);
                    if(begin==std::string::npos)return std::string{};
                    const auto value=begin+marker.size(),end=source.find('"',value);
                    return end==std::string::npos?std::string{}:source.substr(value,end-value);
                };
                auto number=[&](const std::string &source,const char *name) {
                    const auto marker=std::string("\"")+name+"\":";
                    const auto begin=source.find(marker);
                    if(begin==std::string::npos)return std::string{};
                    const auto value=begin+marker.size(),end=source.find_first_not_of("0123456789",value);
                    return source.substr(value,end==std::string::npos?std::string::npos:end-value);
                };
                const auto identityBegin=json.find("\"identity\":{");
                const auto identityEnd=identityBegin==std::string::npos?std::string::npos:json.find('}',identityBegin);
                if(identityBegin==std::string::npos||identityEnd==std::string::npos)continue;
                const auto identity=json.substr(identityBegin,identityEnd-identityBegin+1);
                const auto token=field(json,"token");
                if(!homeLinkAckSent && json.find("\"action\":\"navigation\"")!=std::string::npos &&
                   json.find("\"body\":\"span-linked-body\"")!=std::string::npos) {
                    const auto request=field(json,"requestToken"),page=field(json,"pageToken");
                    const auto revision=number(json,"revision"),word=field(json,"word");
                    check(!token.empty()&&!request.empty()&&!page.empty()&&!revision.empty()&&!word.empty(),
                          "linked page has authenticated apply receipt");
                    auto appliedIdentity=identity;
                    const std::string sourceId="\"dictionaryId\":\"span-only:1\"";
                    const auto sourcePos=appliedIdentity.find(sourceId);
                    if(sourcePos!=std::string::npos)
                        appliedIdentity.replace(sourcePos,sourceId.size(),"\"dictionaryId\":\"electronic:1\"");
                    const auto ack="{\"version\":1,\"action\":\"navigation-applied\",\"token\":\""+token+
                        "\",\"requestToken\":\""+request+"\",\"pageToken\":\""+page+
                        "\",\"revision\":"+revision+","+appliedIdentity+",\"word\":\""+word+"\"}";
                    Bytes framed;put(framed,ack.size());framed.insert(framed.end(),ack.begin(),ack.end());
                     check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                           static_cast<ssize_t>(framed.size()),"acknowledge linked page before Home");
                    if(std::getenv("ATOK_TEST_DETAIL_SAME_ID_TABS")) {
                        sameIdFirstResultPage=page;
                        sameIdFirstResultRevision=revision;
                        sameIdFirstIdentity=appliedIdentity;
                        auto siblingIdentity=identity;
                        const std::string oldId="\"dictionaryId\":\"span-only:1\"";
                        const auto siblingPos=siblingIdentity.find(oldId);
                        check(siblingPos!=std::string::npos,"sibling navigation source slot");
                        siblingIdentity.replace(siblingPos,oldId.size(),"\"dictionaryId\":\"span-only:0\"");
                        const auto siblingAction=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                            sameIdRootToken+"\",\"requestToken\":\"same-target-second\","+siblingIdentity+
                            ",\"pageToken\":\""+sameIdRootPage+"\",\"revision\":"+sameIdRootRevision+
                            ",\"word\":\"sibling-word\"}";
                        Bytes next;put(next,siblingAction.size());
                        next.insert(next.end(),siblingAction.begin(),siblingAction.end());
                        check(send(STDIN_FILENO,next.data(),next.size(),MSG_NOSIGNAL)==
                              static_cast<ssize_t>(next.size()),"navigate sibling tab to same target ID");
                        homeLinkAckSent=true;
                        sameIdSecondSent=true;
                        continue;
                    }
                    // Let the engine's event loop consume the receipt before
                    // the paired test process injects Home.
                    usleep(100000);
                    if(const char *marker=std::getenv("ATOK_TEST_DETAIL_HOME_SIGNAL")) {
                        const int markerFd=open(marker,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
                        check(markerFd>=0&&write(markerFd,"H",1)==1,"signal Home resume fixture");
                        close(markerFd);
                    }
                    homeLinkAckSent=true;
                    homeOldToken=token;homeOldIdentity=identity;homeOldPage=page;
                    homeOldRevision=revision;
                    continue;
                }
                if(sameIdSecondSent&&!sameIdThirdSent &&
                   json.find("\"action\":\"navigation\"")!=std::string::npos &&
                   field(json,"requestToken")=="same-target-second") {
                    const auto request=field(json,"requestToken"),page=field(json,"pageToken");
                    const auto revision=number(json,"revision"),word=field(json,"word");
                    check(!token.empty()&&!request.empty()&&!page.empty()&&!revision.empty()&&!word.empty(),
                          "sibling linked page has apply identity");
                    auto appliedIdentity=identity;
                    const std::string sourceId="\"dictionaryId\":\"span-only:0\"";
                    const auto sourcePos=appliedIdentity.find(sourceId);
                    check(sourcePos!=std::string::npos,"sibling tab retains its own identity");
                    appliedIdentity.replace(sourcePos,sourceId.size(),"\"dictionaryId\":\"electronic:1\"");
                    const auto ack=std::string("{\"version\":1,\"action\":\"navigation-applied\",\"token\":\"")+
                        token+"\",\"requestToken\":\""+request+"\",\"pageToken\":\""+page+
                        "\",\"revision\":"+revision+","+appliedIdentity+",\"word\":\""+word+"\"}";
                    const auto third=std::string("{\"version\":1,\"action\":\"navigate\",\"token\":\"")+
                        token+"\",\"requestToken\":\"same-target-preserved-page\","+sameIdFirstIdentity+
                        ",\"pageToken\":\""+sameIdFirstResultPage+"\",\"revision\":"+
                        sameIdFirstResultRevision+",\"word\":\"third-word\"}";
                    Bytes framed;put(framed,ack.size());framed.insert(framed.end(),ack.begin(),ack.end());
                    put(framed,third.size());framed.insert(framed.end(),third.begin(),third.end());
                    check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                          static_cast<ssize_t>(framed.size()),"reuse first tab page after same-ID sibling transition");
                    sameIdThirdSent=true;
                }
                const char *rootBodyEnv=std::getenv("ATOK_TEST_DETAIL_HOME_ROOT_BODY");
                const std::string rootBodyName=rootBodyEnv?rootBodyEnv:"correction-span-body";
                if(homeLinkAckSent&&!homeReplayFollowupSent &&
                   json.find("\"action\":\"display\"")!=std::string::npos &&
                   json.find("\"body\":\""+rootBodyName+"\"")!=std::string::npos) {
                    const auto revision=number(json,"revision"),page=field(json,"pageToken");
                    const auto id=field(identity,"dictionaryId");
                    check(!token.empty()&&!revision.empty()&&!page.empty()&&
                          (id=="span-only:1"||id=="electronic:1"),
                          "Home replay restores original selected root tab");
                    const auto rootPage=page+":"+id;
                    const auto ack="{\"version\":1,\"action\":\"navigation-applied\",\"token\":\""+token+
                        "\",\"requestToken\":\"root\",\"pageToken\":\""+rootPage+
                        "\",\"revision\":"+revision+","+identity+",\"word\":\"\"}";
                    Bytes framed;put(framed,ack.size());framed.insert(framed.end(),ack.begin(),ack.end());
                    const auto stale="{\"version\":1,\"action\":\"navigate\",\"token\":\""+homeOldToken+
                        "\",\"requestToken\":\"home-old-token\","+homeOldIdentity+
                        ",\"pageToken\":\""+homeOldPage+"\",\"revision\":"+homeOldRevision+
                        ",\"word\":\"stale-old-page\"}";
                    put(framed,stale.size());framed.insert(framed.end(),stale.begin(),stale.end());
                    const auto action="{\"version\":1,\"action\":\"navigate\",\"token\":\""+token+
                        "\",\"requestToken\":\"home-root-research\","+identity+
                        ",\"pageToken\":\""+rootPage+"\",\"revision\":"+revision+
                        ",\"word\":\"linked-again\"}";
                    put(framed,action.size());framed.insert(framed.end(),action.begin(),action.end());
                    check(send(STDIN_FILENO,framed.data(),framed.size(),MSG_NOSIGNAL)==
                          static_cast<ssize_t>(framed.size()),"reack restored root and search it again");
                    homeReplayFollowupSent=true;
                }
            }
        }
    }
    close(fd);
    return 0;
}
int main(int argc, char **argv)
{
    if (std::getenv("ATOK_TEST_DETAIL_CAPTURE")) return helperCapture();
    const std::string mode=argc>1?argv[1]:"";
    windowActionSequence=0;
    const bool homeExplainFixture=mode=="--end-hidden-span-q22-home-explain";
    const bool explainTransient=mode=="--explain-transient" || mode=="--explain-transient-engine" ||
        mode=="--explain-transient-handoff" || mode=="--explain-transient-mismatch";
    const bool explainTransientMismatch=mode=="--explain-transient-mismatch";
    const bool explainTransientHandoff=mode=="--explain-transient-handoff";
    const uint32_t explainTransientCode=mode=="--explain-transient-engine"?5u:3u;
    const bool explainFixture=mode=="--explain" || mode=="--explain-stale" || mode=="--explain-dictionaries" ||
        homeExplainFixture || explainTransient;
    const bool explainUnsupported=mode=="--explain-unsupported";
    const bool explainUnknownError=mode=="--explain-unknown-error";
    const bool explainSideEffect=mode=="--explain-side-effect";
    const bool explainPermanentNegative=explainUnsupported || explainUnknownError || explainSideEffect || explainTransientMismatch;
    const bool explainStale=mode=="--explain-stale";
    const bool cursorDiagnostics=mode=="--cursor-diagnostics" || mode=="--cursor-diagnostics-off";
    const bool cursorDiagnosticsEnabled=mode=="--cursor-diagnostics";
    audioFixture=mode=="--audio-dictionaries"||mode=="--audio-navigation"||mode=="--end-hidden-span-audio";
    hiddenSpanFixture=cursorDiagnostics || mode.rfind("--end-hidden-span",0)==0;
    const bool q22SpanHomeReturn=mode=="--end-hidden-span-q22-home-return" ||
        mode=="--end-hidden-span-q22-home-explain";
    const bool q22SpanLinkFixture=mode=="--end-hidden-span-q22-link"||q22SpanHomeReturn;
    const bool q22SpanGapFixture=mode=="--end-hidden-span-q22-gap";
    const bool q22LateRootTabFixture=mode=="--end-hidden-span-q22-late-root-tab";
    const bool q22SpanNavigationFixture=q22SpanLinkFixture||q22SpanGapFixture||q22LateRootTabFixture;
    correctionSpanFixture=mode.rfind("--end-hidden-span-correction",0)==0;
    const bool correctionSpanNonroot=mode=="--end-hidden-span-correction-schema2-nonroot";
    const bool correctionSpanBadWord=mode=="--end-hidden-span-correction-schema2-badword";
    const bool correctionSpanMultiHop=mode=="--end-hidden-span-correction-schema2-multihop";
    const bool correctionSpanCancel=mode=="--end-hidden-span-correction-cancel";
    const bool correctionSpanLinkOldWorker=mode=="--end-hidden-span-correction-schema2-old-worker-link";
    const bool correctionSpanSupersede=mode=="--end-hidden-span-correction-schema2-supersede";
    const bool correctionSpanLinkEState=mode=="--end-hidden-span-correction-schema2-link-estate";
    const bool correctionSpanLinkStale=mode=="--end-hidden-span-correction-schema2-link-stale";
    const bool correctionSpanNoRootAck=mode=="--end-hidden-span-correction-schema2-no-ack";
    const bool correctionSpanBadRootAck=mode=="--end-hidden-span-correction-schema2-bad-ack";
    const bool correctionSpanLateRootAck=mode=="--end-hidden-span-correction-schema2-late-ack";
    const bool correctionSpanLegacyViewer=mode=="--end-hidden-span-correction-schema2-legacy-viewer";
    const bool correctionSpanHomeReturn=mode=="--end-hidden-span-correction-schema2-home-return";
    const bool correctionSpanSameTargetTabs=mode=="--end-hidden-span-correction-same-target-tabs";
    const bool spanHomeReturn=correctionSpanHomeReturn||q22SpanHomeReturn;
    const std::string spanHomeRootBody=q22SpanHomeReturn?"dictionary-body-B":"correction-span-body";
    const bool correctionSpanSchema2=correctionSpanFixture;
    const bool hiddenSpanCancel=mode=="--end-hidden-span-cancel";
    correctionSpanResources=mode=="--end-hidden-span-correction-resources"||correctionSpanHomeReturn;
    correctionSpanAudio=mode.rfind("--end-hidden-span-correction-audio",0)==0;
    correctionAudioMissing=mode=="--end-hidden-span-correction-audio-missing";
    correctionAudioOtherId=mode=="--end-hidden-span-correction-audio-other-id";
    correctionAudioMalformed=mode=="--end-hidden-span-correction-audio-malformed";
    correctionSpanOldWorker=mode=="--end-hidden-span-correction-old-worker";
    correctionSpanMismatch=mode=="--end-hidden-span-correction-mismatch";
    correctionSpanWireMalformed=mode=="--end-hidden-span-correction-wire-malformed";
    correctionSpanEState=mode=="--end-hidden-span-correction-estate";
    correctionSpanSideEffect=mode=="--end-hidden-span-correction-side-effect";
    correctionSpanOtherSession=mode=="--end-hidden-span-correction-other-session";
    correctionSpanHide=mode=="--end-hidden-span-correction-hide";
    correctionSpanStale=mode=="--end-hidden-span-correction-stale";
    correctionSpanFocus=mode=="--end-hidden-span-correction-focus";
    correctionSpanFailure=correctionSpanOldWorker||mode=="--end-hidden-span-correction-malformed"||
        mode=="--end-hidden-span-correction-multi"||correctionSpanMismatch||correctionSpanStale||correctionSpanFocus||
        correctionSpanWireMalformed||correctionSpanEState||correctionSpanSideEffect||correctionSpanHide||
        correctionAudioMissing||correctionAudioOtherId||correctionAudioMalformed;
    hiddenSpanFailure=mode=="--end-hidden-span-headword"?1:
        mode=="--end-hidden-span-caret"?2:mode=="--end-hidden-span-no-snapshot"?3:0;
    hiddenEndFixture=hiddenSpanFixture || (argc>1&&(std::string(argv[1]).rfind("--end-hidden-change-",0)==0 ||
        std::string(argv[1])=="--end-hidden" ||
        std::string(argv[1])=="--end-hidden-dictionaries"));
    if(argc>1 && std::string(argv[1]).rfind("--end-hidden-change-",0)==0)
        hiddenIdentityMutation=std::string(argv[1]).substr(std::string("--end-hidden-change-").size());
    const bool unsupported = argc > 1 && std::string(argv[1]) == "--unsupported";
    const bool crash = argc > 1 && std::string(argv[1]) == "--crash";
    const bool stale = argc > 1 && std::string(argv[1]) == "--stale";
    const bool atokDisabled = argc > 1 && std::string(argv[1]) == "--atok-disabled";
    const bool dictionaryOff = argc > 1 && (std::string(argv[1]) == "--dictionary-off" ||
        std::string(argv[1]) == "--dictionary-off-manual");
    const bool atokManual = hiddenEndFixture || (argc > 1 && (std::string(argv[1]) == "--atok-manual" ||
        std::string(argv[1]) == "--dictionary-off-manual"));
    const bool settingsInvalid=argc>1&&std::string(argv[1])=="--settings-invalid";
    const bool settingsError=argc>1&&std::string(argv[1])=="--settings-error";
    const bool settingsNoReply=argc>1&&std::string(argv[1])=="--settings-no-reply";
    const bool settingsMalformed=argc>1&&std::string(argv[1])=="--settings-malformed";
    const bool settingsWrongToken=argc>1&&std::string(argv[1])=="--settings-wrong-token";
    const bool settingsMissing=argc>1&&std::string(argv[1])=="--settings-missing";
    const bool settingsReordered=argc>1&&std::string(argv[1])=="--settings-reordered";
    const bool settingsWrongKey=argc>1&&std::string(argv[1])=="--settings-wrong-key";
    const bool settingsWrongSection=argc>1&&std::string(argv[1])=="--settings-wrong-section";
    const bool multisessionAfter=argc>1&&std::string(argv[1])=="--settings-multisession-after";
    const bool multisessionOnly=argc>1&&std::string(argv[1])=="--settings-multisession-only";
    const bool configured = argc > 1 && std::string(argv[1]) == "--configured";
    const bool disabledMode=atokDisabled||configured;
    const bool expectNoDetail=disabledMode||multisessionOnly||settingsInvalid||settingsError||settingsNoReply||settingsMalformed||settingsWrongToken||
        settingsWrongKey||settingsWrongSection;
    const bool releaseFast = argc > 1 && std::string(argv[1]) == "--release-fast";
    const bool releaseTest = releaseFast || (argc > 1 && std::string(argv[1]) == "--release");
    const bool lifetime = argc > 1 && std::string(argv[1]) == "--lifetime";
    const bool suppressedFixture = argc > 1 && std::string(argv[1]) == "--homonym-suppressed";
    const bool insertCapabilityOn=mode=="--insert-capability";
    const bool insertCapabilityOff=mode=="--insert-capability-off";
    const bool insertCapabilityLegacy=mode=="--insert-capability-legacy-viewer";
    const bool insertSpanCapability=mode=="--end-hidden-span-correction-insert-capability";
    const bool insertSpanCapabilityOff=mode=="--end-hidden-span-correction-insert-span-off";
    const bool insertQ22=mode=="--end-hidden-span-insert-confirm";
    const bool insertQ26=mode=="--end-hidden-span-correction-insert-confirm" ||
        mode=="--end-hidden-span-correction-insert-active-tab-stale" ||
        mode=="--end-hidden-span-correction-insert-after-navigation";
    const bool insertSpanConfirm=insertQ22||insertQ26;
    const bool insertMode=mode.rfind("--insert-confirm",0)==0 || insertSpanConfirm;
    const bool insertSuccess=mode=="--insert-confirm" || mode=="--insert-confirm-double" ||
        mode=="--end-hidden-span-insert-confirm" ||
        mode=="--end-hidden-span-correction-insert-confirm" ||
        mode=="--end-hidden-span-correction-insert-after-navigation";
    const bool insertNoClear=mode=="--insert-confirm-no-clear";
    const bool insertForward=mode=="--insert-confirm-forward";
    const bool insertCommit=mode=="--insert-confirm-commit";
    const bool insertError=mode=="--insert-confirm-error";
    const bool insertCompositeError=mode=="--insert-confirm-error-forward-stale-commit";
    const bool insertCompositeCommit=mode=="--insert-confirm-commit-forward-stale-commit";
    const bool insertFocusRace=mode=="--insert-confirm-focus-race";
    const bool insertFollowup=insertCompositeError||insertCompositeCommit||insertFocusRace||
        insertForward||insertCommit||insertError;
    const bool insertQuarantine=mode=="--insert-confirm-quarantine";
    const bool insertDrift=mode=="--insert-confirm-drift";
    const bool insertStaleDisplay=mode=="--insert-confirm-stale-display";
    const bool insertStaleRequest=mode=="--insert-confirm-stale-request";
    const bool insertStaleActiveTab=mode=="--end-hidden-span-correction-insert-active-tab-stale";
    const bool insertFocusOut=mode=="--insert-confirm-focus-out";
    const bool insertOtherContext=mode=="--insert-confirm-other-context";
    const bool insertTimeout=mode=="--insert-confirm-timeout";
    const bool navigationStale = argc > 1 && std::string(argv[1]) == "--navigation-stale";
    const bool navigationOutside = argc > 1 && std::string(argv[1]) == "--navigation-outside";
    const bool navigationClassificationA=mode=="--navigation-classification-a";
    const bool navigationClassificationChi=mode=="--navigation-classification-chi";
    const bool navigationClassification=navigationClassificationA||navigationClassificationChi;
    const bool navigationChain = argc > 1 && std::string(argv[1]) == "--navigation-chain";
    const bool navigationMiss = argc > 1 && std::string(argv[1]) == "--navigation-outside-miss";
    const bool audioNavigationMode = mode=="--audio-navigation";
    const bool navigationMode = navigationStale || navigationOutside || navigationChain || navigationMiss ||
        navigationClassification || mode=="--navigation" || audioNavigationMode;
    const bool resourceBudgetMode=argc>1&&std::string(argv[1])=="--resource-budget";
    const bool endImmediate=atokManual || (argc>1&&(std::string(argv[1])=="--end-immediate" || std::string(argv[1])=="--end-immediate-homonym"));
    duplicateOpeningShowFixture=endImmediate;
    const bool dictionaryMode = audioFixture || hiddenSpanFixture || resourceBudgetMode || navigationMode || insertCapabilityOn || insertCapabilityOff || insertCapabilityLegacy || insertSpanCapabilityOff || insertMode || mode=="--explain-dictionaries" || (argc > 1 && (std::string(argv[1]) == "--dictionaries" || std::string(argv[1])=="--end-immediate" ||
        std::string(argv[1])=="--end-hidden-dictionaries"));
    try {
        int readyPipe[2]={-1,-1},gatePipe[2]={-1,-1};
        int endPipe[2]={-1,-1};
        int navigationPipe[2]={-1,-1};
        int homeWorkerPipe[2]={-1,-1};
        int homeReplayPipe[2]={-1,-1};
        int insertPipe[2]={-1,-1},insertGate[2]={-1,-1};
        if(homeExplainFixture) {
            check(pipe2(homeWorkerPipe,O_CLOEXEC|O_NONBLOCK)==0,"second Home worker observation pipe");
            check(pipe2(homeReplayPipe,O_CLOEXEC|O_NONBLOCK)==0,"Home replay completion barrier pipe");
        }
        if(dictionaryMode||disabledMode) check(pipe2(endPipe,O_CLOEXEC|O_NONBLOCK)==0,"End observation pipe");
        if(audioNavigationMode)
            check(pipe2(navigationPipe,O_CLOEXEC|O_NONBLOCK)==0,"navigation acceptance pipe");
        if(insertMode) {
            check(pipe2(insertPipe,O_CLOEXEC|O_NONBLOCK)==0,"insert escape notification pipe");
            check(pipe2(insertGate,O_CLOEXEC)==0,"insert escape gate pipe");
        }
        if(stale||navigationStale||correctionSpanStale||correctionSpanFocus||correctionSpanLinkStale||
           explainTransient||explainPermanentNegative) {
            check(pipe2(readyPipe,O_CLOEXEC|O_NONBLOCK)==0,"stale readiness pipe");
            check(pipe2(gatePipe,O_CLOEXEC)==0,"stale reply gate");
        }
        Mock mock([unsupported,stale,expectNoDetail,disabledMode,atokManual,dictionaryOff,settingsInvalid,settingsError,settingsNoReply,settingsMalformed,settingsWrongToken,settingsMissing,settingsReordered,settingsWrongKey,settingsWrongSection,multisessionAfter,multisessionOnly,releaseTest,lifetime,suppressedFixture,dictionaryMode,navigationMode,navigationStale,navigationOutside,navigationChain,navigationClassification,navigationClassificationA,navigationClassificationChi,navigationMiss,resourceBudgetMode,endImmediate,insertMode,insertFollowup,insertFocusRace,insertFocusOut,insertOtherContext,insertStaleActiveTab,insertNoClear,insertForward,insertCommit,insertError,insertCompositeError,insertCompositeCommit,insertQuarantine,insertDrift,insertStaleDisplay,insertStaleRequest,insertTimeout,explainFixture,explainUnsupported,explainUnknownError,explainSideEffect,explainPermanentNegative,explainStale,explainTransient,explainTransientCode,explainTransientMismatch,q22SpanNavigationFixture,q22SpanGapFixture,q22LateRootTabFixture,spanHomeReturn,correctionSpanSameTargetTabs,homeExplainFixture,
                    correctionSpanOldWorkerMode=correctionSpanOldWorker,correctionSpanMalformed=mode=="--end-hidden-span-correction-malformed",
                    correctionSpanMulti=mode=="--end-hidden-span-correction-multi",
                    correctionSpanWireMalformed=correctionSpanWireMalformed,correctionSpanEState=correctionSpanEState,
                    correctionSpanSideEffect=correctionSpanSideEffect,correctionSpanMismatch=correctionSpanMismatch,
                    correctionSpanOtherSession=correctionSpanOtherSession,correctionSpanHide=correctionSpanHide,
                    correctionSpanStale=correctionSpanStale,
                    correctionSpanFocus=correctionSpanFocus,explainTransientHandoff,
                    correctionSpanSchema2=correctionSpanSchema2,correctionSpanNonroot=correctionSpanNonroot,
                    correctionSpanMultiHop=correctionSpanMultiHop,
                    correctionSpanSupersede=correctionSpanSupersede,
                    correctionSpanLinkEState=correctionSpanLinkEState,
                    correctionSpanLinkStale=correctionSpanLinkStale,
                    correctionSpanNoRootAck=correctionSpanNoRootAck,
                    correctionSpanBadRootAck=correctionSpanBadRootAck,
                    correctionSpanLateRootAck=correctionSpanLateRootAck,
                    correctionSpanLegacyViewer=correctionSpanLegacyViewer,
                    correctionSpanLinkOldWorker=correctionSpanLinkOldWorker,
                     readyWrite=readyPipe[1],gateRead=gatePipe[0],endWrite=endPipe[1],navigationWrite=navigationPipe[1],
                      insertReady=insertPipe[1],insertGateRead=insertGate[0],
                      homeWorkerWrite=homeWorkerPipe[1],homeReplayRead=homeReplayPipe[0]](int fd) {
            bool shown = false;
            bool homeWorkerObserved=false;
            bool dictionariesLoaded=false;
            unsigned inputCount=0;
            unsigned ensureCount=0,detailCount=0,dictionaryCount=0;
            unsigned explainQueries=0;
            unsigned navigationSearchCount=0;
            unsigned spanLinkCount=0;
            unsigned insertEscapeCount=0;
            unsigned insertFocusOffCount=0;
            unsigned insertFollowupKeyCount=0;
            bool spanLinkFailureSeen=false;
            escapeKeyObserved=false;
            uint32_t correctionRequest=0;
            uint32_t disabledCachedFlags=3;
            uint32_t cachedAvailabilityFlags=0;
            for (;;) {
                unsigned char first[4];
                auto n = recv(fd, first, 4, MSG_PEEK);
                if (!n) break;
                if (n < 0 && errno == EINTR) continue;
                check(n > 0, "mock read");
                auto q = readFrame(fd);
                auto type = u32(q.data()+8);
                if(insertMode && type==Focus && q.size()>=24 && u32(q.data()+20)==0)
                    ++insertFocusOffCount;
                if(type==Key && q.size()>=32 &&
                   (u32(q.data()+20)==27 || u32(q.data()+24)==0xff1b)) {
                    escapeKeyObserved=true;
                }
                uint32_t windowActionKind=0;
                if(correctionSpanFixture && type==26) {
                    correctionRequest=u32(q.data()+12);
                    check(q.size()==28 && u32(q.data()+20)==2u && u32(q.data()+24)==1u,
                          "correction span cache query is fixed schema only");
                    check(++dictionaryCount==1,"correction span query is issued once");
                    if(correctionSpanOldWorkerMode) {
                        writeBytes(fd,response(q,Error,integers({1})));
                        writeBytes(fd,response(q,Done,integers({1})));continue;
                    }
                    if(correctionSpanStale||correctionSpanFocus) {
                        const char ready='r';
                        check(write(readyWrite,&ready,1)==1,"signal pending correction fetch");
                        char release;
                        check(read(gateRead,&release,1)==1,"wait for stale correction input");
                    }
                    if(correctionSpanEState) {
                        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
                        writeBytes(fd,response(q,Error,integers({3})));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(true)));
                        writeBytes(fd,response(q,Done,integers({3})));continue;
                    }
                    if(correctionSpanOtherSession)
                        writeBytes(fd,responseSession(q,Snapshot,99,selectedDetailState(false)));
                    if(correctionSpanSideEffect) {
                        Bytes committed;asciiText(committed,"x");
                        writeBytes(fd,response(q,Commit,committed));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(true)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    Bytes payload;put(payload,correctionSpanSchema2?2:1);
                    utf16Text(payload,correctionSpanMalformed?u"誤":u"漢字");
                    if(correctionSpanSchema2)put(payload,1);
                    const auto count=correctionSpanMulti?11u:(correctionSpanSchema2?2u:1u);put(payload,count);
                    if(correctionSpanMulti) {
                        writeBytes(fd,response(q,114,payload));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(true)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    for(unsigned i=0;i<count;++i) {
                        asciiText(payload,correctionSpanSchema2?((correctionSpanMismatch||correctionSpanWireMalformed)?"bogus:0":(i?"span-only:1":"span-only:0")):correctionSpanWireMalformed?"bogus:0":
                            (correctionSpanMismatch?"electronic:2":(i?"electronic:0":"electronic:1")));
                        asciiText(payload,i?"Other dictionary":"Correction dictionary");
                        asciiText(payload,i?"other-body":"correction-span-body");
                        if(correctionSpanSchema2) {
                            if(correctionSpanResources && i==0) {
                                put(payload,2);put(payload,1);
                                syntheticResources(payload,true);
                            } else if(correctionSpanAudio && i==1) {
                                put(payload,2);put(payload,1);put(payload,1);
                                put(payload,3);put(payload,17);
                                put(payload,correctionAudioMalformed?18:17);
                                asciiText(payload,"");put(payload,0);
                            } else { put(payload,0);put(payload,0);put(payload,0); }
                        }
                        else if(correctionSpanAudio && i==1) {
                            put(payload,1);put(payload,3);put(payload,17);
                            put(payload,correctionAudioMalformed?18:17);
                            asciiText(payload,"");put(payload,0);
                        } else if(correctionSpanResources)syntheticResources(payload,true);
                        else put(payload,0);
                    }
                    if(correctionSpanAudio && !correctionAudioMissing && !correctionAudioMalformed) {
                        const std::string audioId=correctionAudioOtherId?"span-only:0":
                            correctionSpanSchema2?"span-only:1":"electronic:1";
                        for(uint32_t index=0;index<2;++index) {
                            auto chunk=integers({1});asciiText(chunk,audioId);
                            put(chunk,17);put(chunk,17);put(chunk,131072);
                            put(chunk,index*65536);
                            put(chunk,65536);chunk.resize(chunk.size()+65536,0);
                            if(!index) chunk[chunk.size()-65536]=0xff;
                            writeBytes(fd,response(q,111,chunk));
                        }
                    }
                    writeBytes(fd,response(q,114,payload));
                    if(correctionSpanLinkEState)
                        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
                    writeBytes(fd,response(q,Snapshot,selectedDetailState(true)));
                    writeBytes(fd,response(q,Done,integers({0})));continue;
                }
                if((correctionSpanSchema2 || q22SpanNavigationFixture) && type==27) {
                    check(!q22SpanGapFixture,"q22 identity gaps must not authorize q27");
                    ++spanLinkCount;
                    const auto expectedSpanLinks=q22LateRootTabFixture?2u:
                        correctionSpanSameTargetTabs?3u:
                        ((correctionSpanMultiHop || correctionSpanLegacyViewer || spanHomeReturn) &&
                         spanLinkCount>1?2u:1u);
                    check(spanLinkCount<=expectedSpanLinks,
                          "only the expected authenticated link hops may be requested");
                    if(correctionSpanLinkEState) {
                        writeBytes(fd,responseSession(q,InputQuarantined,99,integers({1,2})));
                        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
                        writeBytes(fd,response(q,Error,integers({3})));
                        writeBytes(fd,response(q,Done,integers({3})));
                        spanLinkFailureSeen=true;
                        continue;
                    }
                    if(correctionSpanLinkOldWorker) {
                        writeBytes(fd,response(q,Error,integers({1})));
                        writeBytes(fd,response(q,Done,integers({1})));
                        continue;
                    }
                    if(correctionSpanLinkStale) {
                        const char ready='r';
                        check(write(readyWrite,&ready,1)==1,"signal pending span-link request");
                        char release;
                        check(read(gateRead,&release,1)==1,"release stale span-link result");
                    }
                    if(correctionSpanSupersede) usleep(250000);
                    const bool secondHop=correctionSpanMultiHop && spanLinkCount==2;
                    const bool rootRepeat=correctionSpanLegacyViewer && spanLinkCount==2;
                    auto wireWord=[&](size_t offset,const char *expected) {
                        const auto n=u32(q.data()+offset);
                        if(n!=std::strlen(expected) || offset+4+2*n>q.size()) return false;
                        for(uint32_t i=0;i<n;++i)
                            if(q[offset+4+2*i]!=0 ||
                               q[offset+5+2*i]!=static_cast<uint8_t>(expected[i])) return false;
                        return true;
                    };
                    if(q22LateRootTabFixture) {
                        check(q.size()>36,"late root link request has a full source identity");
                        const bool first=spanLinkCount==1,second=spanLinkCount==2;
                        check((first && u32(q.data()+20)==1u && u32(q.data()+24)==correctionRequest &&
                               u32(q.data()+28)==1u && wireWord(32,"linked-word")) ||
                              (second && u32(q.data()+20)==1u && u32(q.data()+24)==correctionRequest &&
                               u32(q.data()+28)==0u && wireWord(32,"late-root-second-word")),
                              "late-root first visit keeps slot-indexed links and rejects stale root receipts");
                        Bytes payload;put(payload,1);put(payload,correctionRequest);
                        put(payload,u32(q.data()+28));put(payload,1);
                        asciiText(payload,first?"linked-word":"late-root-second-word");
                        asciiText(payload,first?"electronic:0":"electronic:2");
                        asciiText(payload,"Linked dictionary");
                        asciiText(payload,first?"span-linked-body":"late-root-second-body");
                        writeBytes(fd,response(q,116,payload));
                        writeBytes(fd,response(q,Done,integers({0})));
                        continue;
                    }
                    const bool sameTargetRequest=correctionSpanSameTargetTabs &&
                        spanLinkCount<=3 && u32(q.data()+20)==(spanLinkCount==3?2u:1u) &&
                        u32(q.data()+24)==correctionRequest &&
                        u32(q.data()+28)==(spanLinkCount==2?0u:1u) &&
                        (spanLinkCount==3
                            ? wireWord(36,"linked-word")&&wireWord(62,"third-word")
                            : wireWord(32,spanLinkCount==1?"linked-word":"sibling-word"));
                    const bool requestMatches=q.size()>36 &&
                          (correctionSpanSameTargetTabs ? sameTargetRequest :
                          spanLinkCount==((secondHop||rootRepeat||(spanHomeReturn&&spanLinkCount==2))?2u:1u) &&
                          u32(q.data()+20)==(secondHop?2u:1u) &&
                          u32(q.data()+24)==correctionRequest &&
                          u32(q.data()+28)==(correctionSpanNonroot?0u:1u) &&
                          (secondHop ? (q.size()==88 && u32(q.data()+32)==2 &&
                           wireWord(36,"linked-word") && wireWord(62,"second-word")) :
                             spanHomeReturn&&spanLinkCount==2 ? wireWord(32,"linked-again") :
                             rootRepeat ? (u32(q.data()+20)==1 && wireWord(32,"root-again")) :
                             wireWord(32,"linked-word")));
                    check(requestMatches,
                          "span link request matches selected root and q26/q22");
                    Bytes payload; put(payload,1); put(payload,correctionRequest);
                    put(payload,correctionSpanNonroot?0:
                        (correctionSpanSameTargetTabs&&spanLinkCount==2?0:1)); put(payload,1);
                    asciiText(payload,correctionSpanSameTargetTabs&&spanLinkCount==2?"sibling-word":
                        correctionSpanSameTargetTabs&&spanLinkCount==3?"third-word":
                        spanHomeReturn&&spanLinkCount==2?"linked-again":
                        secondHop?"second-word":rootRepeat?"root-again":"linked-word");
                    asciiText(payload,correctionSpanNonroot?"electronic:0":"electronic:1");
                    asciiText(payload,"Linked dictionary");
                    asciiText(payload,spanHomeReturn&&spanLinkCount==2?"home-root-research-body":
                        secondHop?"span-second-hop-body":
                        rootRepeat?"span-root-repeat-body":"span-linked-body");
                    writeBytes(fd,response(q,116,payload));
                    writeBytes(fd,response(q,Done,integers({0})));continue;
                }
                if(correctionSpanFixture)
                    check(type!=19 && type!=21 && type!=22,
                          "correction span must use cache-only query, not dictionary search");
                if(hiddenSpanFixture && shown)
                    check(type!=EnsureDetail && type!=GetDetail && type!=QueryDictionaries,
                        "page-less span must not manufacture a candidate ordinal");
                if(type==22) {
                    dictionariesLoaded=true;
                    check(hiddenSpanFixture && shown,"current-span request only after explicit hidden End");
                    check(q.size()==28 && u32(q.data()+20)==2 && u32(q.data()+24)==1,
                        "current-span request opts into quarantine notice, no arbitrary AUX or search word");
                    check(++dictionaryCount==1,"repeated opening End must not duplicate span consult");
                    correctionRequest=u32(q.data()+12);
                    usleep(250000);
                    auto b=integers({1});asciiText(b,hiddenSpanFailure==1?"b":"a");put(b,2);
                    asciiText(b,"electronic:0");asciiText(b,"Dictionary A");
                    asciiText(b,audioFixture?"dictionary-body-A<SOUND source=17 />":"dictionary-body-A");syntheticResources(b,false);
                     asciiText(b,q22SpanGapFixture?"electronic:2":"electronic:1");asciiText(b,"Dictionary B");
                    asciiText(b,"dictionary-body-B");syntheticResources(b,true);
                    if(audioFixture)syntheticAudio(fd,q,"electronic:0");
                    writeBytes(fd,response(q,110,b));
                    if(hiddenSpanFailure) {
                        if(hiddenSpanFailure!=3) {
                            auto state=selectedDetailState(true);
                            if(hiddenSpanFailure==2) {
                                // Same text and decoration, different real caret.
                                for(size_t i=28;i<32;i++)state[i]=0;
                            }
                            writeBytes(fd,response(q,Snapshot,state));
                        }
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                }
                // A settings GUI or another live session also receives a
                // snapshot in ordinary STATE/GetProperty transactions.
                // It must not invalidate the active input session's readback.
                if((type==State || type==AuxGet) && !multisessionAfter)
                    writeBytes(fd,responseSession(q,Snapshot,99,selectedDetailState(false)));
                if(type==AuxGet) {
                    check(u32(q.data()+40)==0x04200003,"settings query is read-only");
                    const auto token=u32(q.data()+44);
                    size_t offset=52;
                    auto readString=[&]() {
                        auto count=u32(q.data()+offset);offset+=4;
                        std::u16string value;
                        for(uint32_t i=0;i<count;++i){value.push_back(char16_t(q[offset])<<8|q[offset+1]);offset+=2;}
                        return value;
                    };
                    std::vector<std::u16string> strings;
                    while(offset<q.size()) strings.push_back(readString());
                    check(!strings.empty()&&strings[0]==u"入力・変換","settings section correlation");
                    if(strings.size()==2&&strings[1]==u"漢字入力モード") {
                        check(u32(q.data()+24)==5&&u32(q.data()+28)==2&&u32(q.data()+48)==1,
                              "single-key input mode getter envelope");
                        auto aux=integers({4,7,3,7,3,0x04300003,token,1,0,1});
                        utf16Text(aux,strings[0]);utf16Text(aux,strings[1]);utf16Text(aux,u"Ｒ漢");
                        writeBytes(fd,response(q,AuxReply,aux));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    if(strings.size()==2&&strings[1]==u"入力文字種") {
                        auto aux=integers({4,7,3,7,3,0x04300003,token,1,0,1});
                        utf16Text(aux,strings[0]);utf16Text(aux,strings[1]);utf16Text(aux,u"ひらがな");
                        writeBytes(fd,response(q,AuxReply,aux));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    check(strings.size()==3&&strings[1]==u"同音語用例の表示"&&strings[2]==u"同音語用例の遅延表示",
                          "two requested ATOK detail keys");
                    check(u32(q.data()+24)==5&&u32(q.data()+28)==3&&u32(q.data()+32)==5&&
                          u32(q.data()+36)==3&&u32(q.data()+48)==2,
                          "detail GetProperty count envelope");
                    if(settingsError) {
                        writeBytes(fd,response(q,Error,integers({3})));
                        writeBytes(fd,response(q,Done,integers({3})));continue;
                    }
                    if(settingsNoReply) {
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    if(settingsMalformed) {
                        auto malformed=integers({4,1,1,4});
                        writeBytes(fd,response(q,AuxReply,malformed));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                        writeBytes(fd,response(q,Done,integers({0})));continue;
                    }
                    std::u16string display=disabledMode?u"しない":u"する";
                    std::u16string delay=atokManual?u"しない":u"する";
                    if(settingsInvalid)display=u"不明";
                    if(settingsMissing)display.clear(),delay.clear();
                    auto aux=integers({4,7,5,7,5,0x04300003,token+(settingsWrongToken?1u:0u),1,0,2});
                    utf16Text(aux,settingsWrongSection?u"辞書引き":strings[0]);
                    if(settingsReordered) {
                        utf16Text(aux,settingsWrongKey?u"不正なキー":strings[2]);utf16Text(aux,delay);
                        utf16Text(aux,strings[1]);utf16Text(aux,display);
                    } else {
                        utf16Text(aux,settingsWrongKey?u"不正なキー":strings[1]);utf16Text(aux,display);
                        utf16Text(aux,strings[2]);utf16Text(aux,delay);
                    }
                    writeBytes(fd,response(q,AuxReply,aux));
                    if(!multisessionOnly) writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                    if(multisessionAfter)
                        writeBytes(fd,responseSession(q,Snapshot,99,selectedDetailState(false)));
                    writeBytes(fd,response(q,Done,integers({0})));continue;
                }
                if (type == Key) {
                    ++inputCount;
                    auto code = u32(q.data()+20);
                    const auto character=u32(q.data()+24);
                    const bool homeKey=code==0x24u && character==0xff50u;
                    if(homeExplainFixture && homeKey) {
                        char replayMarker=0;
                        check(read(homeReplayRead,&replayMarker,1)==1 && replayMarker=='H',
                              "Home worker request is permitted only after root replay");
                        check(!homeWorkerObserved,"only the second Home reaches the LE worker");
                        homeWorkerObserved=true;
                        const char workerMarker='H';
                        check(write(homeWorkerWrite,&workerMarker,1)==1,"signal second Home worker delivery");
                    }
                    check(!spanHomeReturn || code!=0x24u || character!=0xff50u ||
                          homeExplainFixture,
                          "eligible Home press must be handled locally, not sent to the worker");
                    /* The synthetic LE owns the key meaning and emits the
                     * corresponding window action in this KEY transaction.
                     * End is only the fixture's chosen trigger; the FE must
                     * forward it unchanged and react to the notification. */
                    if(shown && (code==0xff57u || code==0x23u) && !dictionariesLoaded)
                        windowActionKind=correctionSpanHide?3:1;
                    else if(shown && (code==0xff57u || code==0x23u) && dictionaryMode && dictionariesLoaded)
                        windowActionKind=2;
                    if((dictionaryMode && dictionariesLoaded && (code==0x23 || code==0xff57)) ||
                       (disabledMode && (code==0x23 || code==0xff57))) {
                        char mark='E';
                        ssize_t written;
                        do { written=write(endWrite,&mark,1); } while(written<0 && errno==EINTR);
                        check(written==1,"report End key to fixture");
                    }
                    if(insertMode && code==27) {
                        check(++insertEscapeCount==1,"explicit confirmation emits at most one internal Escape");
                        const char signal='E';
                        check(write(insertReady,&signal,1)==1,"notify parent of internal Escape");
                        char release;
                        check(read(insertGateRead,&release,1)==1,"wait until parent queues post-click key");
                        if(insertTimeout) {
                            usleep(4000000);
                            close(fd);
                            return;
                        }
                        if(insertError) {
                            writeBytes(fd,response(q,Error,integers({1})));
                            writeBytes(fd,response(q,Done,integers({1})));
                            continue;
                        }
                        if(insertCompositeError || insertCompositeCommit) {
                            auto staleCommit=[&] {
                                Bytes payload;asciiText(payload,"stale internal commit");
                                writeBytes(fd,response(q,Commit,payload));
                            };
                            if(insertCompositeError) {
                                writeBytes(fd,response(q,Error,integers({1})));
                                staleCommit();
                                writeBytes(fd,response(q,Forward,integers({27,0xff1b,0})));
                                staleCommit();
                                writeBytes(fd,response(q,Done,integers({1})));
                            } else {
                                staleCommit();
                                writeBytes(fd,response(q,Forward,integers({27,0xff1b,0})));
                                staleCommit();
                                writeBytes(fd,response(q,Done,integers({0})));
                            }
                            shown=false;
                            continue;
                        }
                        if(insertQuarantine)
                            writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
                        if(insertForward)
                            writeBytes(fd,response(q,Forward,integers({27,0xff1b,0})));
                        if(insertCommit) {
                            Bytes forbidden;asciiText(forbidden,"worker commit");
                            writeBytes(fd,response(q,Commit,forbidden));
                        }
                        if(!insertForward && !insertCommit) shown=insertNoClear;
                    } else if(insertMode && code==10) {
                        if(insertFollowup) ++insertFollowupKeyCount;
                        Bytes commit;asciiText(commit,"after");writeBytes(fd,response(q,Commit,commit));shown=false;
                    } else if (code==0xff1b) {
                        shown=false;
                    } else if (code == 10) {
                        Bytes commit; asciiText(commit, "a");
                        writeBytes(fd, response(q, Commit, commit)); shown = false;
                    } else shown = !explainTransientHandoff;
                }
                if (type == GetDetail) {
                    if(endImmediate) check(++detailCount==1,"repeated opening End must not duplicate detail reads");
                    if(insertMode) ++detailCount;
                    check(!expectNoDetail,"disabled/failed detail settings must not query worker");
                    if(stale && inputCount==1) {
                        char signal='1';
                        check(write(readyWrite,&signal,1)==1,"signal pending old detail");
                        check(read(gateRead,&signal,1)==1,"wait for superseding input");
                    } else if(releaseTest && inputCount==1) usleep(150000);
                    if(suppressedFixture && inputCount>=2) {
                        auto b=integers({2,2,0});
                        asciiText(b,"");asciiText(b,"");asciiText(b,"");put(b,0);
                        writeBytes(fd,response(q,DetailReply,b),true);
                        writeBytes(fd,responseSession(q,Snapshot,99,selectedDetailState(false)));
                        writeBytes(fd,response(q,Done,integers({0})));
                        continue;
                    }
                    if (unsupported) {
                        writeBytes(fd, response(q, Error, integers({1})));
                        writeBytes(fd, response(q, Done, integers({1})));
                        continue;
                    }
                    bool available=shown && !(lifetime && inputCount==2);
                    if(lifetime && inputCount==3) usleep(100000);
                    auto b = integers({2, available ? 1u : 0u, available ? 1u : 0u});
                    asciiText(b, available ? "a" : ""); asciiText(b, "");
                    const std::string selectedBody=available ? (lifetime && inputCount==3 ? "detail-replacement" :
                        (stale ? (inputCount==1 ? "detail-only-old" : "detail-only-new") : "detail-only <not-html>")) : "";
                    asciiText(b,selectedBody);
                    put(b,available?3:0);
                    if(available) { asciiText(b,"a"); asciiText(b,selectedBody); asciiText(b,"other"); asciiText(b,"other-entry-body"); asciiText(b,"another"); asciiText(b,"another-entry-body"); }
                    writeBytes(fd, response(q, DetailReply, b), true);
                    // Successful worker transactions include snapshots for every
                    // live session, not only the requesting ordinary context.
                    writeBytes(fd, responseSession(q, Snapshot, 99, selectedDetailState(false)));
                }
                if (type == 19) {
                    dictionariesLoaded=true;
                    if(audioFixture) {
                        syntheticAudio(fd,q,"electronic:0");
                    }
                    if(dictionaryOff) {
                        // Real LE search=off: availability has no dictionary
                        // bit and the optional body query returns E_ENGINE.
                        writeBytes(fd,response(q,Error,integers({5})));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(shown,1)));
                        writeBytes(fd,response(q,Done,integers({5})));continue;
                    }
                    if(endImmediate) check(++dictionaryCount==1,"repeated opening End must not duplicate dictionary queries");
                    check(u32(q.data()+20)==2,"rich dictionary request schema");
                    auto b=integers({2,1});asciiText(b,"a");
                    put(b,dictionaryMode?((navigationOutside||navigationChain||navigationMiss)?1:2):0);
                    if(dictionaryMode) {
                        asciiText(b,"electronic:0");asciiText(b,"Dictionary A");
                        std::u16string first=navigationClassificationA
                            ?u"dictionary-body-A<A href=\"分類:a\">reference</A>"
                            :navigationClassificationChi
                                ?u"dictionary-body-A<A href=\"分類:地\">reference</A>"
                                :u"dictionary-body-A<A href=\"紀　 \">reference</A>";
                        if(audioFixture)first+=u"<SOUND source=17 type=MP3 />";
                        if(resourceBudgetMode)first+=std::u16string(30000,u'字');
                        utf16Text(b,first);
                        syntheticResources(b,false);
                        if(!navigationOutside&&!navigationChain&&!navigationMiss) {
                            asciiText(b,"electronic:1");asciiText(b,"Dictionary B");
                            if(resourceBudgetMode)utf16Text(b,u"dictionary-body-B"+std::u16string(30000,u'字'));
                            else asciiText(b,"dictionary-body-B");
                            syntheticResources(b,true,resourceBudgetMode);
                        }
                    }
                    writeBytes(fd,response(q,108,b));
                }
                if(type==QueryDictionaryAvailability) {
                    // Native availability refresh updates the cache used by
                    // later ordinary KEY snapshots; it must not revert on End.
                    if(disabledMode)disabledCachedFlags=0;
                    cachedAvailabilityFlags=dictionaryMode?3u:(endImmediate||dictionaryOff)?1u:0u;
                    writeBytes(fd,response(q,Snapshot,selectedDetailState(shown,cachedAvailabilityFlags)));
                    writeBytes(fd,response(q,Done,integers({0})));
                    continue;
                }
                if(type==EnsureDetail && endImmediate) {
                    check(++ensureCount==1,"repeated opening End must not duplicate ensure");
                    usleep(250000);
                }
                if(type==21) {
                    check(navigationMode,"search only after explicit helper action");
                    ++navigationSearchCount;
                    if(navigationChain) {
                        const auto source=navigationSearchCount==1?"electronic:0":"electronic:1";
                        Bytes sourceBytes,wordBytes;
                        asciiText(sourceBytes,source);
                        if(navigationSearchCount==1) utf16Text(wordBytes,u"紀　 ");
                        else utf16Text(wordBytes,u"next");
                        const Bytes payload(q.begin()+20,q.end());
                        check(std::search(payload.begin(),payload.end(),sourceBytes.begin(),sourceBytes.end())!=payload.end() &&
                              std::search(payload.begin(),payload.end(),wordBytes.begin(),wordBytes.end())!=payload.end(),
                              "each explicit request searches its clicked electronic id and exact word");
                        check(navigationSearchCount<=2,"no implicit extra search occurs");
                    } else {
                        auto expected=integers({2,1});asciiText(expected,"electronic:0");
                        const std::u16string expectedWord=navigationClassificationA?u"分類:a":
                            navigationClassificationChi?u"分類:地":u"紀　 ";
                        utf16Text(expected,expectedWord);
                        check(Bytes(q.begin()+20,q.end())==expected,"narrow search payload preserves source id and word");
                    }
                    // Send the actual CLOCK_MONOTONIC acceptance timestamp to
                    // the parent. A marker byte would make the resolved-phase
                    // start depend on when the parent happened to poll.
                    if(navigationWrite>=0) {
                        const uint64_t acceptedAt=fcitx::now(CLOCK_MONOTONIC);
                        ssize_t written;
                        do { written=write(navigationWrite,&acceptedAt,sizeof acceptedAt); }
                        while(written<0 && errno==EINTR);
                        check(written==static_cast<ssize_t>(sizeof acceptedAt),
                              "report navigation acceptance timestamp");
                    }
                    if(navigationStale) {
                        char signal='S';check(write(readyWrite,&signal,1)==1,"signal pending traversal");
                        check(read(gateRead,&signal,1)==1,"release obsolete traversal after new input");
                    }
                    auto b=integers({2,1});
                    if(navigationMiss) {
                        put(b,3);b.insert(b.end(),{0x7d,0x00,0x30,0x00,0x00,0x20});
                        asciiText(b,"");asciiText(b,"");asciiText(b,"");put(b,0);
                    } else if(navigationChain&&navigationSearchCount==2) {
                        put(b,4);b.insert(b.end(),{0x00,0x6e,0x00,0x65,0x00,0x78,0x00,0x74});
                    } else {
                        const std::u16string replyWord=navigationClassificationA?u"分類:a":
                            navigationClassificationChi?u"分類:地":u"紀　 ";
                        utf16Text(b,replyWord);
                    }
                    if(!navigationMiss) {
                        asciiText(b,"electronic:1");
                        asciiText(b,navigationChain&&navigationSearchCount==2?"Resolved again":"Dictionary B");
                        asciiText(b,audioFixture?"navigation-resolved-body<SOUND source=17 />":
                            navigationChain&&navigationSearchCount==1
                                ?"navigation-resolved-body<A href=\"next\">Next link</A>":
                            navigationChain?"navigation-second-hop-body":"navigation-resolved-body");
                    }
                    // Inject slow worker output only in the dedicated phase-deadline regression.
                    if(audioFixture && std::getenv("ATOK_TEST_DETAIL_AUDIO_SLOW_TAIL"))
                        usleep(1200000);
                    if(audioFixture)syntheticAudio(fd,q,"electronic:1");
                    if(navigationMiss) { /* miss has no resources */ }
                    else syntheticResources(b,!audioFixture);
                    writeBytes(fd,response(q,109,b),true);
                }
                if(type==QueryExplain) {
                    ++explainQueries;
                    check(q.size()==24 && u32(q.data()+20)==1,
                          "explanation query is fixed schema 1 only");
                    if(explainTransient && explainQueries==1) {
                        writeBytes(fd,response(q,Error,integers({explainTransientCode})));
                        writeBytes(fd,response(q,Done,integers({explainTransientMismatch?1u:explainTransientCode})));
                        const char marker='r';
                        check(write(readyWrite,&marker,1)==1,"explanation rejection marker");
                        continue;
                    }
                    if(explainUnsupported || explainUnknownError) {
                        writeBytes(fd,response(q,Error,integers({explainUnknownError?9u:1u})));
                        writeBytes(fd,response(q,Done,integers({explainUnknownError?9u:1u})));
                        const char marker='r';
                        check(write(readyWrite,&marker,1)==1,"permanent explanation rejection marker");
                        continue;
                    }
                    if(explainSideEffect) {
                        Bytes committed;asciiText(committed,"x");
                        writeBytes(fd,response(q,Commit,committed));
                        writeBytes(fd,response(q,Snapshot,selectedDetailState(false)));
                        writeBytes(fd,response(q,Done,integers({0})));
                        const char marker='r';
                        check(write(readyWrite,&marker,1)==1,"explanation side-effect marker");
                        continue;
                    }
                    auto explanation=integers({1,0,explainFixture?7u:0u,explainFixture?1u:0u,
                                               explainFixture?2u:0u});
                    asciiText(explanation,shown?"a":"");
                    if(explainFixture) {
                        put(explanation,2);utf16Text(explanation,u"校正題");asciiText(explanation,"000");
                        put(explanation,0);utf16Text(explanation,u"拝読");asciiText(explanation,"01");
                    }
                    writeBytes(fd,response(q,ExplainReply,explanation));
                }
                if (type != Destroy && !(multisessionOnly && type==State)) {
                    auto state=selectedDetailState(shown,disabledMode&&shown?disabledCachedFlags:cachedAvailabilityFlags,windowActionKind);
                    if(insertDrift && type==State && detailCount) {
                        check(state.size()>36,"insert drift preedit offset");
                        state[36]='b';
                    }
                    if(type==QueryExplain && explainStale && state.size()>37) state[37]='b';
                    if(type==State && detailCount && !hiddenIdentityMutation.empty()) mutateHiddenIdentity(state);
                    writeBytes(fd, response(q, Snapshot, state));
                    if(insertFocusRace && type==Key && q.size()>=24 && u32(q.data()+20)==27) {
                        const char signal='S';
                        check(write(insertReady,&signal,1)==1,"signal pre-DONE focus race barrier");
                        char release;
            if(explainTransient && !explainTransientMismatch)
                check(explainQueries==2,"transient explanation rejection must allow the next query");
            if(explainPermanentNegative)
                check(explainQueries==1,"permanent or malformed explanation reply must not be retried");
                        check(read(insertGateRead,&release,1)==1,"release pre-DONE focus race barrier");
                    }
                    if(type==Key && windowActionKind)
                        writeBytes(fd,responseSession(q,Snapshot,99,
                            selectedDetailState(shown,cachedAvailabilityFlags,3)));
                }
                if (multisessionAfter && type==State)
                    writeBytes(fd,responseSession(q,Snapshot,99,selectedDetailState(false)));
                writeBytes(fd, response(q, Done, integers({0})));
            }
            if(navigationChain) {
                if(navigationSearchCount!=2)
                    std::cerr<<"chain ended after searches="<<navigationSearchCount<<"\n";
                check(navigationSearchCount==2,
                      "successful non-miss response publishes electronic:1 for the explicit second search");
            }
            if(navigationMiss)
                check(navigationSearchCount==1,
                      "miss must not publish an ID that enables a second worker search");
            if(correctionSpanLinkEState) {
                check(spanLinkFailureSeen&&!escapeKeyObserved,
                      "type-27 quarantine state never synthesizes an Escape KEY");
            }
            if(spanHomeReturn)
                check(spanLinkCount==2,"Home-restored root remains searchable under the same lease");
            if(correctionSpanSameTargetTabs)
                check(spanLinkCount==3,"first tab's applied page survives a sibling transition to the same dictionary ID");
            if(q22LateRootTabFixture)
                check(spanLinkCount==2,
                      "unvisited root receipt authorizes exactly one further hop and no stale root page");
            if(correctionSpanNoRootAck || correctionSpanBadRootAck || correctionSpanLateRootAck)
                check(spanLinkCount==0,"unacknowledged or stale pages must not reach worker type 27");
            if(correctionSpanHide)
                check(dictionaryCount==0,"hide action must suppress the type-26 cache query");
            if(insertMode)
                check(insertEscapeCount==((insertStaleDisplay || insertStaleRequest ||
                    insertStaleActiveTab || insertDrift)?0u:1u),
                      "successful explicit insertion used one Escape only");
            if(insertFollowup)
                check(insertFollowupKeyCount==1,
                      "a post-cancellation user key is processed after stale internal output");
            if(insertFocusOut || insertOtherContext)
                check(insertFocusOffCount>=1,"focus-out handoff sends FOCUS=0 after insert barrier");
        // The lifetime flow spans two native 1.5 s reservations plus the
        // replacement transaction, so it needs its own mock-child budget.
        // Audio has a bounded 4MiB stream in addition to the native delay.
        // Keep the behaviour deadlines below unchanged; only the child's hang
        // guard must outlive the test so it cannot masquerade as IPC EOF.
        }, (lifetime || insertTimeout || insertFollowup) ? 10u :
           (audioFixture || hiddenEndFixture || correctionSpanLinkEState) ? 12u : 5u);
        if(endPipe[1]>=0) close(endPipe[1]);
        // The mock child keeps its inherited write end for navigation acceptance.
        if(navigationPipe[1]>=0) close(navigationPipe[1]);
        if(insertPipe[1]>=0) close(insertPipe[1]);
        if(insertGate[0]>=0) close(insertGate[0]);
        std::string capture = mock.directory + "/capture.bin";
        const std::string helperStarts=mock.directory+"/helper-starts";
        const std::string homeSignal=mock.directory+"/home-signal";
        const std::string chainActionMarker=mock.directory+"/chain-action";
        int startFile=open(helperStarts.c_str(),O_CREAT|O_EXCL|O_WRONLY,0600);
        check(startFile>=0,"helper start marker"); close(startFile);
        if(navigationMiss) {
            int marker=open(chainActionMarker.c_str(),O_CREAT|O_EXCL|O_WRONLY,0600);
            check(marker>=0,"miss-chain action marker");close(marker);
            setenv("ATOK_TEST_DETAIL_CHAIN_ACTION_MARKER",chainActionMarker.c_str(),1);
        }
        int file = open(capture.c_str(), O_CREAT|O_EXCL|O_WRONLY, 0600);
        check(file >= 0, "capture open"); close(file);
        const std::string executable = privateTestHelper();
        check(!executable.empty(), "create private fixture helper");
        setenv("ATOK_FCITX_SOCKET", mock.path.c_str(), 1);
        setenv("ATOK_FCITX_ALLOW_ISOLATED", "1", 1);
        if(atokDisabled || atokManual)setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
        const char *externalHelper=std::getenv("ATOK_TEST_REAL_DETAIL_HELPER");
        setenv("ATOK_FCITX_DETAIL_HELPER", externalHelper ? externalHelper : executable.c_str(), 1);
        std::string configHome=mock.directory+"/config";
        std::filesystem::create_directory(configHome);
        setenv("FCITX_CONFIG_HOME",configHome.c_str(),1);
        setenv("ATOK_TEST_DETAIL_CAPTURE", capture.c_str(), 1);
        setenv("ATOK_TEST_DETAIL_STARTS",helperStarts.c_str(),1);
        if(insertMode) {
            unsetenv("ATOK_DETAIL_CONFIRM_INSERT");
            unsetenv("ATOK_DETAIL_CONFIRM_INSERT_SPAN");
            setenv("ATOK_TEST_DETAIL_INSERT","1",1);
            setenv("ATOK_TEST_DETAIL_INSERT_MODE",mode.c_str(),1);
        }
        if(insertCapabilityOn) setenv("ATOK_DETAIL_CONFIRM_INSERT","1",1);
        if(insertCapabilityOff) setenv("ATOK_DETAIL_CONFIRM_INSERT","0",1);
        if(insertSpanCapability) {
            setenv("ATOK_DETAIL_CONFIRM_INSERT","1",1);
            setenv("ATOK_DETAIL_CONFIRM_INSERT_SPAN","1",1);
        }
        if(insertSpanCapabilityOff) {
            setenv("ATOK_DETAIL_CONFIRM_INSERT","1",1);
            setenv("ATOK_DETAIL_CONFIRM_INSERT_SPAN","0",1);
        }
        if(navigationMode)setenv("ATOK_TEST_DETAIL_NAVIGATION","1",1);
        if(navigationChain)setenv("ATOK_TEST_DETAIL_NAVIGATION_CHAIN","1",1);
        if(navigationClassificationA)setenv("ATOK_TEST_DETAIL_CLASSIFICATION_WORD","分類:a",1);
        if(navigationClassificationChi)setenv("ATOK_TEST_DETAIL_CLASSIFICATION_WORD","分類:地",1);
        if(navigationMiss)setenv("ATOK_TEST_DETAIL_NAVIGATION_MISS_CHAIN","1",1);
        if (crash) setenv("ATOK_TEST_DETAIL_CRASH", "1", 1);
        const std::string cursorLog=mock.directory+"/cursor.log";
        int savedStderr=-1;
        if(cursorDiagnostics) {
            setenv("ATOK_FCITX_TRACE_DETAIL",cursorDiagnosticsEnabled?"1":"0",1);
            int logFd=open(cursorLog.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
            check(logFd>=0,"cursor diagnostics log");
            savedStderr=dup(STDERR_FILENO);
            check(savedStderr>=0 && dup2(logFd,STDERR_FILENO)>=0,"capture diagnostic stderr");
            close(logFd);
        }
        if(correctionSpanSchema2 && !correctionSpanFailure &&
           (!insertQ26 || mode=="--end-hidden-span-correction-insert-after-navigation")) {
            setenv("ATOK_TEST_DETAIL_SCHEMA2_NAVIGATION","1",1);
        }
        if(spanHomeReturn) {
            setenv("ATOK_TEST_DETAIL_HOME_RETURN","1",1);
            setenv("ATOK_TEST_DETAIL_HOME_SIGNAL",homeSignal.c_str(),1);
            setenv("ATOK_TEST_DETAIL_HOME_ROOT_BODY",spanHomeRootBody.c_str(),1);
            if(q22SpanHomeReturn) setenv("ATOK_TEST_DETAIL_Q22_NAVIGATION","1",1);
        }
        if(correctionSpanSameTargetTabs) {
            setenv("ATOK_TEST_DETAIL_HOME_RETURN","1",1);
            setenv("ATOK_TEST_DETAIL_SAME_ID_TABS","1",1);
        }
        if(correctionSpanMultiHop) setenv("ATOK_TEST_DETAIL_SCHEMA2_MULTIHOP","1",1);
        if(correctionSpanNoRootAck || correctionSpanCancel) setenv("ATOK_TEST_DETAIL_NO_ROOT_ACK","1",1);
        if(correctionSpanBadRootAck) setenv("ATOK_TEST_DETAIL_BAD_ROOT_ACK","1",1);
        if(correctionSpanLateRootAck) setenv("ATOK_TEST_DETAIL_LATE_ROOT_ACK","1",1);
        if(correctionSpanLegacyViewer) setenv("ATOK_TEST_DETAIL_LEGACY_VIEWER","1",1);
        if(correctionSpanSupersede) setenv("ATOK_TEST_DETAIL_SUPERSEDE_LINK","1",1);
        if(correctionSpanNonroot) setenv("ATOK_TEST_DETAIL_NONROOT_NAVIGATION","1",1);
        if(correctionSpanBadWord) setenv("ATOK_TEST_DETAIL_BAD_SPAN_WORD","1",1);
        if(hiddenSpanCancel)
            setenv("ATOK_TEST_DETAIL_SCHEMA1_CANCEL","1",1);
        if(q22SpanNavigationFixture && !q22LateRootTabFixture)
            setenv("ATOK_TEST_DETAIL_Q22_NAVIGATION","1",1);
        if(q22SpanGapFixture)
            setenv("ATOK_TEST_DETAIL_Q22_GAP","1",1);
        if(q22LateRootTabFixture)
            setenv("ATOK_TEST_DETAIL_Q22_LATE_ROOT_TAB","1",1);
        {
            char arg0[]="atok-detail-test", arg1[]="--disable=all";
            char *args[]={arg0,arg1}; optind=0;
            fcitx::Instance instance(2,args); instance.initialize();
            TestContext ic(instance.inputContextManager());
            TestContext other(instance.inputContextManager());
            ic.focusIn();
            std::unique_ptr<TestContext> otherInsertContext;
            if(cursorDiagnostics) {
                ic.setCapabilityFlags(fcitx::CapabilityFlag::RelativeRect);
                ic.setCursorRect(fcitx::Rect().setPosition(120,240).setSize(2,18),1.25);
            }
            bool homeSecondWorkerSeen=false;
            auto expectedForwards=[&] {
                if(homeExplainFixture && homeSecondWorkerSeen)
                    return ic.forwards.size()==1 && ic.forwards[0].sym()==FcitxKey_Home &&
                        ic.releases.size()==1 && ic.releases[0];
                return releaseTest ? ic.forwards.size()==1 && ic.releases.size()==1 && ic.releases[0] &&
                    ic.forwards[0].sym()==FcitxKey_a : ic.forwards.empty();
            };
            Engine engine(&instance);
            if(configured) {
                fcitx::RawConfig legacy;legacy.setValueByPath("ShowExampleWindow","True");
                engine.setConfig(legacy);engine.reloadConfig();
                fcitx::RawConfig initial;engine.getConfig()->save(initial);
                auto option=initial.get("ShowExampleWindow");
                check(!option,"Fcitx detail enable option must be removed; ATOK owns the setting");
            }
            fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
            fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
            engine.activate(entry,activation);
            int stage=0; uint64_t ready=0; bool injected=false;
            bool homePressed=false,homeDone=false;
            uint64_t homeStarted=0;
            unsigned insertObservedEscapeCount=0;
            bool insertCapabilityChecked=false;
            bool correctionSpanGateReleased=false;
            bool explainHandoffKeyPending=false;
            bool outsideEndSent=false;
            bool disabledEndSent=false;
            bool disabledEndObserved=false;
            bool openingEndRepeated=false;
            bool openingTabVerified=false;
            bool activeCycleKeysSent=false;
            unsigned activeCycleKeysDelivered=0;
            uint64_t activeCycleReady=0;
            uint64_t hiddenDisplayReady=0;
            bool cursorRectMoved=false;
            bool cursorScaleChanged=false;
            std::string retainedFrames;
            std::ifstream captureInput(capture,std::ios::binary);
            std::string captureCache;
            auto readCapture=[&]() -> const std::string & {
                captureInput.clear();char buffer[65536];
                for(;;) {
                    captureInput.read(buffer,sizeof buffer);
                    const auto count=captureInput.gcount();
                    check(!captureInput.bad(),"capture read");
                    check(captureCache.size()+static_cast<size_t>(count)<=32u*1024u*1024u,"capture bound");
                    captureCache.append(buffer,static_cast<size_t>(count));
                    if(count<static_cast<std::streamsize>(sizeof buffer))break;
                }
                return captureCache;
            };
            // Audio navigation is observed at three independent stages:
            // initial body, worker type-21 acceptance, and the resolved body.
            // The initial body always keeps its own deadline from the initial
            // KEY, even when the acceptance timestamp arrives first. The
            // parent uses the child's actual monotonic acceptance timestamp,
            // not the poll time, to start the resolved-phase deadline. A
            // delayed resolved tail must not consume the initial budget.
            uint64_t navigationBodyObservedAt=0;
            uint64_t navigationAcceptedAt=0;
            uint8_t navigationAcceptanceBytes[sizeof(uint64_t)]{};
            size_t navigationAcceptanceBytesRead=0;
            bool navigationBodyObserved=false;
            bool navigationAcceptedObserved=false;
            bool navigationResolvedObserved=false;
            auto navigationPhaseDeadline=[&]() -> uint64_t {
                // Initial display is never replaced by a later phase.
                if(!navigationBodyObserved) return ready+2500000u;
                if(!navigationAcceptedObserved) return navigationBodyObservedAt+2500000u;
                return navigationAcceptedAt+2500000u;
            };
            auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                fcitx::now(CLOCK_MONOTONIC)+10000,0,
                [&](fcitx::EventSourceTime *event,uint64_t now) {
                    char signal;
                    if(insertMode) {
                        if(!stage && !engine.busy()) {
                            fcitx::KeyEvent initial(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,initial);
                            check(initial.accepted(),"insert fixture initial key accepted");
                            stage=1; ready=now;
                        } else if(stage==1 && insertSpanConfirm && !injected &&
                                  now-ready>(atokManual?1700000u:100000u)) {
                            fcitx::KeyEvent end(&ic,fcitx::Key(FcitxKey_End));
                            engine.keyEvent(entry,end);
                            check(end.accepted(),"span insert fixture End accepted");
                            injected=true;
                        } else if(stage==1 && read(insertPipe[0],&signal,1)==1) {
                            ++insertObservedEscapeCount;
                            if(insertSuccess || (insertFollowup && !insertFocusRace)) {
                                fcitx::KeyEvent after(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,after);
                                check(after.accepted(),"post-click key accepted during reset barrier");
                            }
                            if(insertFocusOut || insertOtherContext) {
                                fcitx::InputContextEvent focusOut(&ic,fcitx::EventType::InputContextFocusOut);
                                engine.deactivate(entry,focusOut);
                                if(insertOtherContext) {
                                    otherInsertContext=std::make_unique<TestContext>(instance.inputContextManager());
                                    otherInsertContext->focusIn();
                                    fcitx::InputContextEvent focusIn(otherInsertContext.get(),
                                        fcitx::EventType::InputContextFocusIn);
                                    engine.activate(entry,focusIn);
                                }
                            }
                            check(write(insertGate[1],&signal,1)==1,"release Escape state after key is deferred");
                            stage=2;
                        } else if(stage==2 && insertFocusRace &&
                                  read(insertPipe[0],&signal,1)==1 && signal=='S') {
                            ic.focusOut();
                            ic.focusIn();
                            fcitx::KeyEvent afterFocusRace(&ic,fcitx::Key(FcitxKey_Return));
                            engine.keyEvent(entry,afterFocusRace);
                            check(afterFocusRace.accepted(),
                                  "user key after focus race is accepted by the reactivated context");
                            check(write(insertGate[1],&signal,1)==1,
                                  "release pre-DONE focus race barrier");
                        } else if((stage==2 || (stage==1 && now-ready>2600000u)) &&
                                  !engine.busy() && now-ready>500000u &&
                                  ((!insertSuccess && !insertFollowup) ||
                                   (insertFollowup && ic.commits.size()>=1) ||
                                   (insertSuccess && ic.commits.size()>=2) ||
                                   now-ready>8000000u)) {
                            stage=2;
                            if(insertSuccess) {
                                check(ic.commits.size()==2 && ic.commits[0]=="insert text" &&
                                      ic.commits[1]=="after",
                                      "explicit insertion precedes the key accepted during its barrier");
                                check(ic.deliveryOrder.size()==2 &&
                                      ic.deliveryOrder[0]=="commit:insert text" &&
                                      ic.deliveryOrder[1]=="commit:after",
                                      "deferred KEY reaches the application after commitString");
                                check(ic.forwards.empty(),"insert Escape and ordered key synthesize no forwarded key");
                                const auto &frames=readCapture();
                                const auto display=frames.find("\"action\":\"display\"");
                                const auto body=frames.find(insertQ26?"correction-span-body":"dictionary-body-B");
                                const auto hide=frames.rfind("\"action\":\"hide\",\"scope\":\"detail\"");
                                check(display!=std::string::npos && body>display && hide>body,
                                      "successful insert closes only after its displayed body");
                                check(frames.find("\"insertCapability\":1")!=std::string::npos,
                                      "insert is sent only after capability negotiation");
                            } else if(insertFollowup) {
                                check(ic.commits.size()==1 && ic.commits[0]=="after",
                                      "stale internal COMMITs are excluded while the later user key commits");
                                check(ic.deliveryOrder.size()==1 &&
                                      ic.deliveryOrder[0]=="commit:after",
                                      "only the later user key reaches the application");
                                check(ic.forwards.empty(),
                                      "internal Escape FORWARD and stale output never reach the application");
                            } else {
                                check(ic.commits.empty(),"failed/stale explicit insert never commits");
                                if(otherInsertContext)
                                    check(otherInsertContext->commits.empty(),
                                          "handoff target receives no text from the old display intent");
                                check(ic.forwards.empty(),"failed/stale internal Escape never forwards");
                                if(insertStaleDisplay || insertStaleRequest ||
                                   insertStaleActiveTab || insertDrift)
                                    check(insertObservedEscapeCount==0,"stale display or input drift is rejected before Escape");
                                else
                                    check(insertObservedEscapeCount==1,"post-validation failure emits at most one Escape");
                            }
                            instance.eventLoop().exit(); return true;
                        }
                        event->setTime(now+10000);event->setOneShot();return true;
                    }
                    // Observe the capture file before the worker pipe so the
                    // phase order is the real protocol order even when both
                    // become readable between two event-loop turns.
                    if(audioNavigationMode && stage==1 && !navigationBodyObserved) {
                        const auto &early=readCapture();
                        if(early.find("dictionary-body-B")!=std::string::npos) {
                            navigationBodyObservedAt=now;
                            navigationBodyObserved=true;
                            // This deadline is independent of acceptance and
                            // must hold even if the pipe was observed first.
                            check(navigationBodyObservedAt<=ready+2500000u,
                                  "initial detail displayed before phase deadline");
                            if(navigationAcceptedObserved)
                                check(navigationAcceptedAt<=
                                      navigationBodyObservedAt+2500000u,
                                      "worker accepted navigation before phase deadline");
                        }
                    }
                    if(audioNavigationMode && stage==1 && !navigationAcceptedObserved &&
                       navigationPipe[0]>=0) {
                        while(navigationAcceptanceBytesRead<sizeof(navigationAcceptedAt)) {
                            const auto count=read(navigationPipe[0],
                                navigationAcceptanceBytes+navigationAcceptanceBytesRead,
                                sizeof(navigationAcceptedAt)-navigationAcceptanceBytesRead);
                            if(count<0 && errno==EINTR) continue;
                            if(count<=0) break;
                            navigationAcceptanceBytesRead+=static_cast<size_t>(count);
                        }
                        if(navigationAcceptanceBytesRead==sizeof(navigationAcceptedAt)) {
                            std::memcpy(&navigationAcceptedAt,navigationAcceptanceBytes,
                                        sizeof(navigationAcceptedAt));
                            navigationAcceptedObserved=true;
                            if(navigationBodyObserved)
                                check(navigationAcceptedAt<=
                                      navigationBodyObservedAt+2500000u,
                                      "worker accepted navigation before phase deadline");
                        }
                    }
                    if(stale && stage==1 && !injected && read(readyPipe[0],&signal,1)==1) {
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b));
                        engine.keyEvent(entry,key);check(key.accepted(),"input while detail pending");
                        injected=true;
                        check(write(gatePipe[1],&signal,1)==1,"release obsolete detail after new input");
                    }
                    if((correctionSpanStale||correctionSpanFocus||correctionSpanLinkStale) &&
                       stage==1 && !correctionSpanGateReleased &&
                       read(readyPipe[0],&signal,1)==1) {
                        if(correctionSpanFocus) {
                            ic.focusOut();
                        } else {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b));
                            engine.keyEvent(entry,key);
                            check(key.accepted(),correctionSpanLinkStale?
                                "input while span-link traversal pending":"input while correction fetch pending");
                        }
                        correctionSpanGateReleased=true;
                        check(write(gatePipe[1],&signal,1)==1,"release invalidated correction fetch");
                    }
                    if(explainHandoffKeyPending && !engine.busy()) {
                        fcitx::KeyEvent next(&other,fcitx::Key(FcitxKey_b));
                        engine.keyEvent(entry,next);
                        check(next.accepted(),"handoff input after explanation rejection is accepted");
                        explainHandoffKeyPending=false;
                    }
                    if(correctionSpanFocus && correctionSpanGateReleased &&
                       !correctionSpanFocusReturned && !engine.busy()) {
                        ic.focusIn();
                        correctionSpanFocusReturned=true;
                    }
                    if(navigationStale&&stage==1&&!injected&&read(readyPipe[0],&signal,1)==1) {
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b));
                        engine.keyEvent(entry,key);check(key.accepted(),"input while traversal pending");
                        injected=true;check(write(gatePipe[1],&signal,1)==1,"release obsolete traversal");
                    }
                    if(releaseTest && !releaseFast && stage==1 && !injected && now-ready>50000) {
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a),true,321);
                        engine.keyEvent(entry,key);check(key.accepted(),"release while detail pending");
                        injected=true;
                    }
                    // The strict notification fixture covers duplicate show
                    // events without injecting a second KEY that would change
                    // the LE input generation and correctly stale the fetch.
                    if(endImmediate && injected && !openingEndRepeated &&
                       now-ready>(atokManual?1800000u:200000u)) {
                        openingEndRepeated=true;
                    }
                    if(spanHomeReturn) {
                        if(!homePressed) {
                            std::ifstream signalFile(homeSignal,std::ios::binary);
                            char signal=0;signalFile.read(&signal,1);
                            const bool explainVisible=!homeExplainFixture ||
                                readCapture().find("\"scope\":\"explain\"")!=std::string::npos;
                            if(signal=='H' && !engine.busy() && explainVisible) {
                                if(homeExplainFixture)
                                    check(explainVisible,"wait for explanation display before first Home");
                                fcitx::KeyEvent home(&ic,fcitx::Key(FcitxKey_Home));
                                engine.keyEvent(entry,home);
                                check(home.accepted(),"Home from an acknowledged linked span page is captured");
                                fcitx::KeyEvent repeatHome(&ic,fcitx::Key(FcitxKey_Home,
                                    fcitx::KeyStates(fcitx::KeyState::Repeat)));
                                engine.keyEvent(entry,repeatHome);
                                check(repeatHome.accepted(),"Home auto-repeat stays paired with the captured press");
                                fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_Home),true,323);
                                engine.keyEvent(entry,release);
                                check(release.accepted(),"paired Home release is consumed with the captured press");
                                homePressed=true;homeStarted=now;
                            }
                        } else if(!homeDone) {
                            const auto &frames=readCapture();
                            const auto firstDisplay=frames.find("\"action\":\"display\"");
                            const auto replayDisplay=firstDisplay==std::string::npos?std::string::npos:
                                frames.find("\"action\":\"display\"",firstDisplay+1);
                            if(replayDisplay!=std::string::npos &&
                                frames.find("home-root-research-body")!=std::string::npos &&
                                !engine.busy()) {
                                const auto rootBody=frames.rfind("\"body\":\""+spanHomeRootBody+"\"");
                                const auto linkedBody=frames.find("\"body\":\"span-linked-body\"");
                                const auto resumedSearch=frames.find("\"requestToken\":\"home-root-research\"");
                                check(rootBody!=std::string::npos&&linkedBody<rootBody&&
                                      resumedSearch!=std::string::npos&&resumedSearch>rootBody,
                                      "Home restores the original root body before a later root search");
                                if(homeExplainFixture) {
                                    const auto explainHide=frames.rfind("\"action\":\"hide\",\"scope\":\"explain\"");
                                    const auto replay=frames.find("\"forceSelectIdentity\":true");
                                    const auto replayDisplay=frames.rfind("\"action\":\"display\"",replay);
                                    const auto replayAck=frames.find("\"applyAck\":true",replayDisplay);
                                    check(replay!=std::string::npos,
                                          "Home replay explicitly selects the root identity");
                                    check(replayDisplay!=std::string::npos &&
                                          replayAck!=std::string::npos && replayAck<replay,
                                          "Home replay requests root apply acknowledgement");
                                    check(frames.find("\"scope\":\"explain\"")!=std::string::npos,
                                          "explanation scope is displayed during Home replay");
                                    check(explainHide==std::string::npos || explainHide<replay,
                                          "Home replay does not hide the explanation scope");
                                    const char marker='H';
                                    check(write(homeReplayPipe[1],&marker,1)==1,
                                          "release the second Home worker barrier");
                                    fcitx::KeyEvent secondHome(&ic,fcitx::Key(FcitxKey_Home));
                                    engine.keyEvent(entry,secondHome);
                                    check(secondHome.accepted(),"second Home is accepted for normal LE delivery");
                                    fcitx::KeyEvent secondRelease(&ic,fcitx::Key(FcitxKey_Home),true,324);
                                    engine.keyEvent(entry,secondRelease);
                                    check(secondRelease.accepted(),"second Home release follows normal delivery");
                                    homeStarted=now;
                                }
                                const auto firstImage=frames.find("R0lGODlh");
                                check(firstImage!=std::string::npos&&
                                      frames.find("R0lGODlh",firstImage+1)!=std::string::npos,
                                      "root replay retains the original entry resource bytes");
                                homeDone=true;
                            } else {
                                check(now-homeStarted<5000000u,
                                      "Home root display and same-lease follow-up search completed");
                            }
                        } else if(homeExplainFixture && homeDone &&
                                  !homeSecondWorkerSeen) {
                            char marker=0;
                            if(read(homeWorkerPipe[0],&marker,1)==1 && marker=='H')
                                homeSecondWorkerSeen=true;
                        }
                        if(homeExplainFixture && homeDone && !homeSecondWorkerSeen) {
                            check(now-homeStarted<2500000u,"second Home must reach the LE worker");
                            event->setTime(now+10000);event->setOneShot();return true;
                        }
                    }
                    if (!engine.busy()) {
                        if(lifetime && (stage==3 || stage==4)) {
                             const auto &bytes=readCapture();
                            // Candidate operations reserve the native 1.5 s
                            // quiet interval before the next detail query is
                            // issued, so the retention observation must cover
                            // it before expecting the newer transaction.
                            if(now-ready<1800000) {
                                check(bytes.find("\"action\":\"hide\",\"scope\":\"detail\"",retainedFrames.size())==std::string::npos,
                                    "candidate navigation/empty detail must preserve displayed window");
                             } else if(stage==3) {
                                check(bytes.find("\"action\":\"hide\",\"scope\":\"detail\"",retainedFrames.size())==std::string::npos &&
                                      bytes.find("detail-replacement",retainedFrames.size())==std::string::npos,
                                      "empty detail must not replace or hide retained detail scope");
                                fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_c));
                                engine.keyEvent(entry,next);check(next.accepted(),"candidate with new detail accepted");
                                stage=4;ready=now;
                            } else {
                                check(bytes.find("detail-replacement")!=std::string::npos,"valid detail must update retained body");
                                fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                engine.keyEvent(entry,enter);stage=2;
                            }
                            event->setTime(now+10000);event->setOneShot();return true;
                        }
                        if (!stage) {
                            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a));
                            engine.keyEvent(entry,key); check(key.accepted(),"initial key");
                            if(releaseFast) {
                                fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_a),true,321);
                                engine.keyEvent(entry,release);check(release.accepted(),"queued key release accepted");
                            }
                            stage=1; ready=now;
                          } else if (suppressedFixture && stage!=2) {
                              const auto &bytes=readCapture();
                              if(stage==1) {
                                  if(bytes.find("detail-only")==std::string::npos) {
                                      check(now-ready<2500000u,"suppressed fixture did not show the first detail");
                                      event->setTime(now+10000);event->setOneShot();return true;
                                  }
                                  fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                  engine.keyEvent(entry,next);check(next.accepted(),"candidate with suppressed detail accepted");
                                  stage=3;ready=now;
                              } else if(stage==3) {
                                  const auto body=bytes.rfind("detail-only");
                                  const auto hide=bytes.rfind("\"action\":\"hide\",\"scope\":\"detail\"");
                                  if(body==std::string::npos||hide==std::string::npos||hide<body) {
                                      check(now-ready<2500000u,"suppressed reply left the stale detail window open");
                                      event->setTime(now+10000);event->setOneShot();return true;
                                  }
                                  check(bytes.find("\"action\":\"display\"",body)==std::string::npos,
                                      "suppressed reply must not publish stale detail");
                                  fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                  engine.keyEvent(entry,enter);check(enter.accepted(),"input survives suppressed detail");
                                  stage=2;ready=now;
                              }
                              event->setTime(now+10000);event->setOneShot();return true;
                          } else if (stage==1) {
                              const auto &bytes=readCapture();
                               if(explainTransient || explainPermanentNegative) {
                                  if(!injected && !engine.busy()) {
                                      char marker=0;
                                      if(read(readyPipe[0],&marker,1)==1) {
                                          check(bytes.find("\"format\":\"explain\"")==std::string::npos,
                                                "rejected explanation must not reach the helper");
                                          if(explainTransientHandoff) {
                                              ic.focusOut();
                                              fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                                              engine.deactivate(entry,out);
                                              other.focusIn();
                                              fcitx::InputContextEvent in(&other,fcitx::EventType::InputContextFocusIn);
                                              engine.activate(entry,in);
                                              explainHandoffKeyPending=true;
                                              injected=true;ready=now;
                                          } else if(explainTransientMismatch) {
                                              // Mismatched ERROR/DONE invalidates the optional
                                              // client transaction; its permanent failure is
                                              // asserted without pretending input remains active.
                                              injected=true;ready=now;
                                          } else {
                                              fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                              engine.keyEvent(entry,next);
                                              check(next.accepted(),"next input after explanation rejection is accepted");
                                              injected=true;ready=now;
                                          }
                                      }
                                  } else if(injected && bytes.find("\"format\":\"explain\"")!=std::string::npos) {
                                      check(explainTransient && !explainPermanentNegative,
                                            "permanent or malformed explanation failure must stay closed");
                                      check(ic.commits.empty() && ic.forwards.empty() &&
                                            other.commits.empty() && other.forwards.empty(),
                                            "explanation retry has no input side effects");
                                      stage=2;
                                      instance.eventLoop().exit();return true;
                                  }
                                  if(injected && explainPermanentNegative && !engine.busy() && now-ready>300000u) {
                                      check(bytes.find("\"format\":\"explain\"")==std::string::npos,
                                            "permanent or malformed explanation failure must not reopen");
                                      check(ic.commits.empty() && ic.forwards.empty() &&
                                            other.commits.empty() && other.forwards.empty(),
                                            "rejected explanation response has no input side effects");
                                      stage=2;instance.eventLoop().exit();return true;
                                  }
                                  check(now-ready<2500000u,"explanation must recover on the next input");
                                  event->setTime(now+10000);event->setOneShot();return true;
                              }
                              if(hiddenSpanFailure && injected && now-ready>2200000u) {
                                  check(openingEndRepeated,"repeat exercised while rejected span pending");
                                  check(bytes.find("\"action\":\"display\"")==std::string::npos,
                                      "mismatched or snapshot-less span must not reach viewer");
                                  fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                  engine.keyEvent(entry,enter);stage=2;
                                  event->setTime(now+10000);event->setOneShot();return true;
                              }
                              if(atokManual && !injected)check(bytes.find("detail-only")==std::string::npos,"manual mode must not display automatically after selection delay");
                               if(endImmediate && !injected && now-ready>(atokManual?1700000u:100000u) &&
                                  (hiddenEndFixture || ic.inputPanel().candidateList())) {
                                  check(bytes.find("detail-only")==std::string::npos,"End exercised before automatic display");
                                  fcitx::KeyEvent end(&ic,fcitx::Key(FcitxKey_End));
                                  engine.keyEvent(entry,end);check(end.accepted(),"ATOK notification requests initial detail immediately");
                                 injected=true;
                             }
                            if(stale) check(bytes.find("detail-only-old")==std::string::npos,"stale detail reached helper");
                                  bool displayed=bytes.find(correctionSpanFixture?"correction-span-body":
                                      dictionaryMode ? ((navigationOutside||navigationChain||navigationMiss)?"dictionary-body-A":"dictionary-body-B") :
                                      (stale ? "detail-only-new" : "detail-only"))!=std::string::npos;
                               if(displayed && !insertCapabilityChecked &&
                                   (insertCapabilityOn || insertCapabilityOff ||
                                    insertCapabilityLegacy || insertSpanCapability ||
                                    insertSpanCapabilityOff)) {
                                    if(insertCapabilityOn || insertCapabilityLegacy || insertSpanCapability)
                                        check(bytes.find("\"insertCapability\":1")!=std::string::npos,
                                              insertCapabilityLegacy
                                                  ? "legacy viewer receives only an ignorable optional capability field"
                                                  : "explicitly enabled insert capability is attached to display");
                                    else
                                        check(bytes.find("\"insertCapability\"")==std::string::npos,
                                              insertSpanCapabilityOff
                                                  ? "explicit span OFF suppresses the capability on span-only display"
                                                  : "explicit insert OFF suppresses candidate capability");
                                    insertCapabilityChecked=true;
                                }
                                if(insertCapabilityLegacy && displayed) {
                                    check(ic.commits.empty() && ic.forwards.empty(),
                                          "legacy viewer sends no reverse confirmation action");
                                    check(!insertObservedEscapeCount,
                                          "legacy viewer display alone never starts a confirmation barrier");
                                }
                                if(correctionSpanResources&&displayed)
                                    check(bytes.find("R0lGODlh")!=std::string::npos,
                                          "correction dictionary image reaches helper");
                                if(correctionSpanAudio&&displayed) {
                                    check(bytes.find("correction-span-body")!=std::string::npos,
                                          "audio cache response retains dictionary text");
                                    if(!correctionAudioMissing&&!correctionAudioOtherId&&!correctionAudioMalformed) {
                                        check(bytes.find("\"action\":\"audio-chunk\"")!=std::string::npos,
                                              "type-26 audio reaches existing detail helper");
                                        check(bytes.find("\"targetKind\":\"span\"")!=std::string::npos &&
                                              bytes.find("\"dictionaryId\":\"span-only:1\"")!=std::string::npos,
                                              "audio chunk uses the correction-span dictionary identity");
                                        check(bytes.find("\"type\":3,\"key\":17,\"format\":17,\"text\":\"\",\"data\":\"\"")!=std::string::npos,
                                              "audio declaration stays with the same dictionary entry");
                                        check(bytes.size()>131072,
                                              "audio-specific chunks, not just the dictionary body, reach helper");
                                    } else {
                                        check(bytes.find("\"action\":\"audio-chunk\"")==std::string::npos,
                                              "missing, mismatched, or malformed audio is not attached");
                                    }
                                }
                               if(dictionaryMode&&displayed&&!correctionSpanFixture){
                                  if(audioFixture && (!navigationMode || bytes.find("navigation-resolved-body")!=std::string::npos)) {
                                       check(bytes.find("\"action\":\"audio-chunk\"")!=std::string::npos,
                                           "audio bytes must reach helper in dedicated chunks");
                                       check(bytes.find("\"type\":3,\"key\":17,\"format\":17,\"text\":\"\",\"data\":\"\"")!=std::string::npos,
                                           "chunked audio must retain its matching empty resource declaration");
                                       size_t offset=0;unsigned chunks=0;bool complete=true;
                                      while(offset+4<=bytes.size()) {
                                          const auto length=u32(reinterpret_cast<const uint8_t*>(bytes.data()+offset));
                                          check(length>0&&length<=262144,"ordinary helper frame limit unchanged");
                                           if(offset+4+length>bytes.size()) { complete=false;break; }
                                           const auto json=bytes.substr(offset+4,length);
                                           if(json.find("\"action\":\"audio-chunk\"")!=std::string::npos) {
                                               ++chunks;
                                               check(json.find("\"dictionaryId\":\"homonym\"},\"dictionaryId\":\"electronic:0\"")!=std::string::npos ||
                                                   (hiddenSpanFixture && json.find("\"targetKind\":\"span\"")!=std::string::npos &&
                                                    json.find("\"dictionaryId\":\"electronic:0\"")!=std::string::npos) ||
                                                   (navigationMode && json.find("\"requestToken\":\"fixture-1\"")!=std::string::npos &&
                                                    json.find("\"dictionaryId\":\"electronic:1\"")!=std::string::npos),
                                                   "chunk display identity differs from actual resource entry ID");
                                           }
                                           offset+=4+length;
                                       }
                                       if(!complete) {
                                           check(audioNavigationMode?now<=navigationPhaseDeadline():
                                               now-ready<(atokManual?4500000u:2500000u),
                                               "complete helper frame before deadline");
                                           event->setTime(now+10000);event->setOneShot();return true;
                                       }
                                        const bool resolved=bytes.find("navigation-resolved-body")!=std::string::npos;
                                       check((navigationMode&&!resolved?(chunks>=64&&chunks<=128):
                                           chunks==(navigationMode?128u:64u))&&bytes.size()>4194304,
                                           "all 4MiB audio chunks precede display");
                                  }
                                  check(bytes.find("<EXT0A color=blue />")!=std::string::npos,"style definitions reach helper");
                                  if(resourceBudgetMode)check(bytes.find("R0lGODlh")==std::string::npos,"over-budget images omitted without dropping text/style");
                                    else if(!navigationMiss && !navigationChain &&
                                            (!navigationMode || bytes.find("navigation-resolved-body")!=std::string::npos))
                                        check(bytes.find("R0lGODlh")!=std::string::npos,"image bytes reach helper as base64");
                             }
                               if(navigationMode&&!navigationStale)displayed=displayed&&
                                   (navigationMiss?bytes.find("\"miss\":true")!=std::string::npos:
                                    navigationChain?bytes.find("navigation-second-hop-body")!=std::string::npos:
                                    bytes.find("navigation-resolved-body")!=std::string::npos);
                              if(audioNavigationMode && !navigationResolvedObserved &&
                                 bytes.find("navigation-resolved-body")!=std::string::npos) {
                                  navigationResolvedObserved=true;
                                  check(navigationBodyObserved && navigationAcceptedObserved,
                                        "resolved body requires both prior phases");
                                  // Start from the worker's actual acceptance
                                  // timestamp, not the parent poll time.
                                  check(now<=navigationAcceptedAt+2500000u,
                                        "navigation resolved before phase deadline");
                              }
                               if(hiddenEndFixture && !hiddenSpanFailure && displayed) {
                                   if(cursorDiagnostics && !cursorRectMoved) {
                                       ic.setCursorRect(fcitx::Rect().setPosition(121,240).setSize(0,18),1.25);
                                       cursorRectMoved=true;
                                   }
                                   if(cursorDiagnostics && cursorRectMoved && !cursorScaleChanged &&
                                      hiddenDisplayReady && now-hiddenDisplayReady>100000u) {
                                       ic.setCursorRect(fcitx::Rect().setPosition(121,240).setSize(0,18),2.0);
                                       cursorScaleChanged=true;
                                   }
                                   if(!hiddenDisplayReady)hiddenDisplayReady=now;
                                    const auto body=bytes.rfind(correctionSpanFixture?"correction-span-body":
                                        dictionaryMode?"dictionary-body-B":"detail-only");
                                   if(!hiddenIdentityMutation.empty()) {
                                       const auto hidden=bytes.rfind("\"action\":\"hide\"");
                                       check(now-ready<4500000u || (hidden!=std::string::npos && hidden>body),
                                           "changed hidden detail identity must close displayed window");
                                       if(hidden==std::string::npos || hidden<body) {
                                           event->setTime(now+10000);event->setOneShot();return true;
                                       }
                                   } else {
                                   check(bytes.find("\"action\":\"hide\",\"scope\":\"detail\"",body)==std::string::npos,
                                       "unchanged hidden End detail must survive ordinary heartbeat snapshots");
                                  // Cover at least one complete two-second STATE interval after
                                  // opening, rather than committing before the first heartbeat.
                                  if(now-hiddenDisplayReady<2500000u) {
                                       event->setTime(now+10000);event->setOneShot();return true;
                                   }
                                   }
                               }
                               if(navigationStale) {
                                  check(bytes.find("navigation-resolved-body")==std::string::npos,"stale traversal reached helper");
                                   displayed=displayed&&injected;
                               }
                               if(mode=="--explain" && displayed && bytes.find("\"targetKind\":\"explain\"")==std::string::npos) {
                                   check(now-ready<3500000u,"explanation pane did not receive its query result");
                                   event->setTime(now+10000);event->setOneShot();return true;
                               }
                              if(disabledMode&&!disabledEndSent&&now-ready>100000&&ic.inputPanel().candidateList()) {
                                  fcitx::KeyEvent end(&ic,fcitx::Key(FcitxKey_End));
                                  engine.keyEvent(entry,end);check(end.accepted(),"disabled ATOK mode leaves End to input");
                                  fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_End),true,322);
                                  engine.keyEvent(entry,release);check(release.accepted(),"disabled End release passes through");
                                  disabledEndSent=true;
                                  event->setTime(now+10000);event->setOneShot();return true;
                              }
                              if(disabledMode&&disabledEndSent&&!disabledEndObserved) {
                                  char marker;
                                  if(read(endPipe[0],&marker,1)==1) disabledEndObserved=true;
                                  else {event->setTime(now+10000);event->setOneShot();return true;}
                              }
                              if(dictionaryMode && displayed && !hiddenSpanFixture)
                                  check(bytes.find("\"sections\":[{\"heading\":\"a\",\"body\":\"detail-only <not-html>\"},{\"heading\":\"other\",\"body\":\"other-entry-body\"},{\"heading\":\"another\",\"body\":\"another-entry-body\"}]")!=std::string::npos,
                                      "all homonym entries survive combined display");
                              if(!dictionaryMode && displayed)
                                  check(bytes.find("\"sections\":[{\"heading\":\"a\",\"body\":\""+
                                      std::string(stale ? "detail-only-new" : "detail-only <not-html>")+"\"}")!=std::string::npos,
                                       "homonym group survives dictionary-query fallback");
                              if(dictionaryOff && displayed) {
                                  check(bytes.find("electronic:")==std::string::npos,
                                      "search off must not publish electronic dictionary tabs");
                                  check(bytes.find("dictionary-body")==std::string::npos,
                                      "search off must keep only the homonym body");
                              }
                               if (!unsupported && !crash && !expectNoDetail && !correctionSpanFailure && !displayed) {
                                  if(audioNavigationMode)
                                      check(now<=navigationPhaseDeadline(),
                                            "no structured detail delivered to helper before phase deadline");
                                  else
                                    check(now-ready<(atokManual ? 4500000 : endImmediate ? 1000000 :
                                          (stale||navigationChain) ? 4500000 : 2500000),
                                          "no structured detail delivered to helper before deadline");
                              } else if (now-ready>(disabledMode||atokManual?1800000u:100000u)) {
                                 if(disabledMode)check(disabledEndObserved,"disabled mode End pass-through exercised");
                                if(endImmediate) {
                                    check(openingEndRepeated,"exercise End during delayed ensure");
                                    if(!openingTabVerified) {
                                        check(bytes.find("\"action\":\"next\"")==std::string::npos,"opening End must not skip first tab");
                                        openingTabVerified=true;
                                    }
                                }
                                 check(ic.commits.empty() && (disabledMode ?
                                     ic.forwards.size()==1 && ic.forwards[0].sym()==FcitxKey_End &&
                                     ic.releases.size()==1 && ic.releases[0] : expectedForwards()),
                                     "detail query must not commit or synthesize forwarded presses");
                                 check((ic.inputPanel().candidateList()!=nullptr)==!hiddenEndFixture,
                                     "hidden End must not show the candidate list");
                                 if(!hiddenEndFixture)check(ic.inputPanel().candidateList()->candidate(0).comment().toString()==
                                          (dictionaryMode ? "ordinary-short-comment ▶＞" :
                                            (endImmediate||dictionaryOff) ? "ordinary-short-comment ▶" :
                                             "ordinary-short-comment"),
                                         "existing candidate comment preserved");                                  if(lifetime) {
                                     retainedFrames=bytes;
                                     fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b));
                                     engine.keyEvent(entry,next);check(next.accepted(),"candidate without detail accepted");
                                     stage=3;ready=now;
                                     event->setTime(now+10000);event->setOneShot();return true;
                                  }
                                    if(dictionaryMode&&!correctionSpanFixture) {
                                       if(!activeCycleKeysSent) {
                                           for(int cycle=0;cycle<3;++cycle) {
                                               fcitx::KeyEvent end(&ic,fcitx::Key(FcitxKey_End));
                                               engine.keyEvent(entry,end);check(end.accepted(),"active tab KEY reaches ATOK");
                                           }
                                           activeCycleKeysSent=true;activeCycleReady=now;
                                           event->setTime(now+10000);event->setOneShot();return true;
                                       }
                                       char deliveredKeys[8];
                                       const auto delivered=read(endPipe[0],deliveredKeys,sizeof(deliveredKeys));
                                       if(delivered>0)activeCycleKeysDelivered+=static_cast<unsigned>(delivered);
                                       // Replies are serialized; observe all three accepted
                                       // keys without assuming one event-loop turn drains them.
                                       if(activeCycleKeysDelivered<3 && now-activeCycleReady<2500000u) {
                                           event->setTime(now+10000);event->setOneShot();return true;
                                       }
                                       const auto &frames=readCapture();
                                       check(frames.find("\"action\":\"next\"")!=std::string::npos,
                                           "active user-key notifications advance the displayed helper");
                                       check(activeCycleKeysDelivered==3,"each tab KEY reaches ATOK unchanged");
                                  }
                                  fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                                 engine.keyEvent(entry,enter); check(enter.accepted(),"input survives helper/unsupported worker");
                                 stage=2; ready=now;
                            }
                        } else if (stage==2 && ic.commits.size()==1) {
                            check(ic.commits[0]=="a","only genuine commit reaches application");
                             check(disabledMode ? ic.forwards.size()==1 && ic.forwards[0].sym()==FcitxKey_End &&
                                   ic.releases.size()==1 && ic.releases[0] : expectedForwards(),
                                   "only the expected pass-through release may be forwarded");
                               if(!unsupported && !crash && !expectNoDetail && !hiddenSpanFailure && !correctionSpanFailure) {
                                const auto &bytes=readCapture();
                                  const auto lastBody=bytes.rfind(correctionSpanFixture?"correction-span-body":
                                      dictionaryMode?((navigationOutside||navigationChain||navigationMiss)?"dictionary-body-A":"dictionary-body-B"):"detail-only");
                                if(audioFixture)check(bytes.find("\"action\":\"stop-audio\"")!=std::string::npos,
                                    "commit boundary must stop retained audio");
                                if(audioFixture&&navigationMode) {
                                    const auto stopped=bytes.rfind("\"action\":\"stop-audio\"");
                                    const auto resolved=bytes.rfind("navigation-resolved-body");
                                    check(stopped!=std::string::npos&&resolved!=std::string::npos&&stopped>resolved&&
                                        bytes.find("\"dictionaryId\":\"electronic:1\"",stopped)!=std::string::npos,
                                        "resolved navigation audio must receive its own stop identity");
                                }
                                const auto detailHide=bytes.rfind("\"action\":\"hide\",\"scope\":\"detail\"");
                                if(detailHide==std::string::npos || lastBody==std::string::npos || detailHide<=lastBody) {
                                    check(now-ready<3000000,"commit did not hide detail window");
                                    event->setTime(now+10000);event->setOneShot();return true;
                                }
                            }
                             if(dictionaryMode && !correctionSpanFixture && !outsideEndSent) {
                                fcitx::KeyEvent end(&ic,fcitx::Key(FcitxKey_End));
                                engine.keyEvent(entry,end);check(end.accepted(),"outside-conversion End accepted normally");
                                outsideEndSent=true; event->setTime(now+10000);event->setOneShot();return true;
                            }
                             if(dictionaryMode && !correctionSpanFixture && outsideEndSent) {
                                char marker;
                                if(read(endPipe[0],&marker,1)!=1) { event->setTime(now+10000);event->setOneShot();return true; }
                            }
                            instance.eventLoop().exit(); return true;
                        }
                    }
                    event->setTime(now+10000); event->setOneShot(); return true;
                });
            run(instance.eventLoop(),10000000);
            check(stage==2,"detail lifecycle incomplete");
            if(spanHomeReturn)
                check(homePressed&&homeDone,
                      "Home returns to the acknowledged initial root without losing link capability");
            if(navigationChain) {
                std::ifstream stream(capture,std::ios::binary);
                const std::string frames((std::istreambuf_iterator<char>(stream)),{});
                const auto firstNavigation=frames.find("\"action\":\"navigation\"");
                const auto outsideId=frames.find("\"id\":\"electronic:1\"");
                check(firstNavigation!=std::string::npos&&outsideId>firstNavigation,
                      "electronic:1 is first observed only as a resolved result, not an initial tab");
                check(frames.find("\"requestToken\":\"fixture-chain-2\"")!=std::string::npos &&
                      frames.find("\"body\":\"navigation-second-hop-body\"")!=std::string::npos,
                      "the resolved external id receives and returns the explicit second link search");
            }
            if(navigationMiss) {
                std::ifstream stream(capture,std::ios::binary);
                const std::string frames((std::istreambuf_iterator<char>(stream)),{});
                std::ifstream markerStream(chainActionMarker);
                const std::string marker((std::istreambuf_iterator<char>(markerStream)),{});
                check(marker=="N"&&frames.find("\"miss\":true")!=std::string::npos &&
                      frames.find("\"id\":\"electronic:1\"")==std::string::npos,
                      "miss does not register electronic:1; its later explicit request never reaches worker");
            }
            if(correctionSpanEState || correctionSpanLinkEState) {
                auto *quarantine=instance.userInterfaceManager().lookupAction("atokx3-input-quarantine");
                check(quarantine && quarantine->shortText(&ic)=="ATOK: 入力を保護中 — Escapeで手動復旧",
                      "q26/q27 quarantine notice is visible to the user with manual Escape guidance");
                auto actions=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                check(std::find(actions.begin(),actions.end(),quarantine)!=actions.end(),
                      "quarantine status action is attached to the active input context");
                if(correctionSpanLinkEState) {
                    ic.focusOut();
                    EngineQuarantineTestAccess::detach(engine);
                    EngineQuarantineTestAccess::sync(engine);
                    auto detached=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    check(std::find(detached.begin(),detached.end(),quarantine)==detached.end(),
                          "focus loss leaves no visible stale quarantine action");
                    ic.focusIn();
                    EngineQuarantineTestAccess::sync(engine);
                    auto reattached=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    check(std::find(reattached.begin(),reattached.end(),quarantine)!=reattached.end(),
                          "same-session focus return restores quarantine status");
                    const auto currentSession=EngineQuarantineTestAccess::session(engine);
                    const auto staleEpoch=EngineQuarantineTestAccess::epoch(engine)-1;
                    EngineQuarantineTestAccess::deliver(engine,99,2,staleEpoch);
                    auto afterForeign=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    check(std::find(afterForeign.begin(),afterForeign.end(),quarantine)!=afterForeign.end(),
                          "foreign-session recovery notice cannot clear this session's quarantine");
                    EngineQuarantineTestAccess::deliver(engine,currentSession,2,staleEpoch);
                    auto afterRecovery=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    check(std::find(afterRecovery.begin(),afterRecovery.end(),quarantine)==afterRecovery.end(),
                          "same-session recovery notice from an earlier epoch removes stale quarantine status");
                    EngineQuarantineTestAccess::deliver(engine,99,1,staleEpoch);
                    auto afterForeignQuarantine=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    check(std::find(afterForeignQuarantine.begin(),afterForeignQuarantine.end(),quarantine)==
                          afterForeignQuarantine.end(),
                          "foreign-session quarantine notice cannot create a misleading status");
                }
            }
        }
        if(cursorDiagnostics) {
            check(dup2(savedStderr,STDERR_FILENO)>=0,"restore diagnostic stderr");
            close(savedStderr);
            std::ifstream stream(cursorLog);
            const std::string text((std::istreambuf_iterator<char>(stream)),{});
            if(cursorDiagnosticsEnabled) {
                check(text.find("component=cursor event=sample reason=end")!=std::string::npos,
                    "End must sample frontend cursor metadata");
                check(text.find("component=cursor event=sample reason=activate")!=std::string::npos,
                    "activation must sample metadata after tracking the active context");
                check(text.find("reason=end frontend=other")!=std::string::npos,
                    "unknown frontend names must be reduced to a fixed category");
                check(text.find("coordinate_space=relative")!=std::string::npos,
                    "relative rect must not be reported as global coordinates");
                check(text.find("scale=1.25")!=std::string::npos,
                    "cursor diagnostics must sample the actual frontend scale factor");
                check(text.find("rect_x=120 rect_y=240 rect_width=2 rect_height=18")!=std::string::npos,
                    "cursor diagnostics preserve numeric rectangle");
                check(text.find("reason=cursor_changed")!=std::string::npos,
                    "cursor rect changes while detail displayed must be sampled");
                check(text.find("rect_x=121 rect_y=240 rect_width=0 rect_height=18")!=std::string::npos,
                    "zero-width insertion carets must retain their numeric geometry");
                check(text.find("scale=2 ")!=std::string::npos,
                    "scale-only cursor updates must not be lost by duplicate suppression");
                check(text.find("event=retain reason=hidden_heartbeat")!=std::string::npos,
                    "matching hidden heartbeat retention must be observable");
            } else check(text.find("component=cursor")==std::string::npos,
                "disabled diagnostics must not emit cursor metadata");
            unsetenv("ATOK_FCITX_TRACE_DETAIL");
            unlink(cursorLog.c_str());
        }
        unsetenv("ATOK_TEST_DETAIL_CAPTURE"); unsetenv("ATOK_TEST_DETAIL_STARTS"); unsetenv("ATOK_TEST_DETAIL_CRASH");
        unsetenv("ATOK_DETAIL_CONFIRM_INSERT"); unsetenv("ATOK_DETAIL_CONFIRM_INSERT_SPAN");
        unsetenv("ATOK_TEST_DETAIL_INSERT_MODE");
        unsetenv("ATOK_TEST_DETAIL_SCHEMA2_NAVIGATION");
        unsetenv("ATOK_TEST_DETAIL_Q22_NAVIGATION");
        unsetenv("ATOK_TEST_DETAIL_Q22_GAP");
        unsetenv("ATOK_TEST_DETAIL_Q22_LATE_ROOT_TAB");
        unsetenv("ATOK_TEST_DETAIL_SCHEMA2_MULTIHOP");
        unsetenv("ATOK_TEST_DETAIL_NO_ROOT_ACK");
        unsetenv("ATOK_TEST_DETAIL_BAD_ROOT_ACK");
        unsetenv("ATOK_TEST_DETAIL_LATE_ROOT_ACK");
        unsetenv("ATOK_TEST_DETAIL_LEGACY_VIEWER");
        unsetenv("ATOK_TEST_DETAIL_HOME_RETURN");
        unsetenv("ATOK_TEST_DETAIL_HOME_SIGNAL");
        unsetenv("ATOK_TEST_DETAIL_HOME_ROOT_BODY");
        unsetenv("ATOK_TEST_DETAIL_SAME_ID_TABS");
        unsetenv("ATOK_TEST_DETAIL_SUPERSEDE_LINK");
        unsetenv("ATOK_TEST_DETAIL_NONROOT_NAVIGATION");
        unsetenv("ATOK_TEST_DETAIL_BAD_SPAN_WORD");
        unsetenv("ATOK_TEST_DETAIL_SCHEMA1_CANCEL");
        unsetenv("ATOK_TEST_DETAIL_NAVIGATION");
        unsetenv("ATOK_TEST_DETAIL_NAVIGATION_CHAIN");
        unsetenv("ATOK_TEST_DETAIL_NAVIGATION_MISS_CHAIN");
        unsetenv("ATOK_TEST_DETAIL_CHAIN_ACTION_MARKER");
        unsetenv("ATOK_FCITX_DETAIL_HELPER"); unsetenv("ATOK_FCITX_SOCKET");
        unsetenv("ATOK_FCITX_ALLOW_ISOLATED");
        unsetenv("FCITX_CONFIG_HOME");
        mock.wait();
        if(correctionSpanOldWorker)
            check(!escapeKeyObserved,
                  "old-worker E_REQUEST disables only span details and never synthesizes Escape");
        if(hiddenSpanCancel) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            check(frames.find("\"action\":\"navigation\"")!=std::string::npos &&
                  frames.find("\"cancel\":true")!=std::string::npos &&
                  frames.find("\"requestToken\":\"schema2-link\"")!=std::string::npos,
                  "current-span navigation without provenance must be canceled");
        }
        if(q22SpanNavigationFixture) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            if(q22SpanLinkFixture)
                check(frames.find("\"targetKind\":\"span\"")!=std::string::npos &&
                  frames.find("\"id\":\"electronic:1\"")!=std::string::npos &&
                  frames.find("\"requestToken\":\"q22-link\"")!=std::string::npos &&
                  frames.find("span-linked-body")!=std::string::npos,
                  "type-22 reverse-span root acknowledgement authorizes the exact electronic source index");
            else if(q22LateRootTabFixture) {
                check(frames.find("\"targetKind\":\"span\"")!=std::string::npos,
                      "late-root span display keeps its span identity");
                check(frames.find("span-linked-body")!=std::string::npos &&
                      frames.find("\"requestToken\":\"late-root-first\"")!=std::string::npos,
                      "late-root sibling traversal is displayed");
                check(frames.find("late-root-second-body")!=std::string::npos &&
                      frames.find("\"requestToken\":\"late-root-second\"")!=std::string::npos,
                      "unvisited q22 root tab keeps link capability after its first receipt");
                check(frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("\"word\":\"stale-root-word\"")!=std::string::npos,
                      "stale root receipt cannot resurrect a retired root page");
            }
            else
                check(frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("span-linked-body")==std::string::npos,
                      "q22 electronic source index with a compact identity gap fails closed");
        } else if(correctionSpanSchema2 && !correctionSpanFailure && !insertQ26) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            if(!correctionSpanLinkStale) {
                check(frames.find("\"dictionaryId\":\"span-only:1\"")!=std::string::npos,
                      "schema2 selected_index selects the span-only dictionary tab");
                check(frames.find("\"id\":\"span-only:0\"")!=std::string::npos &&
                      frames.find("\"body\":\"correction-span-body\"")!=std::string::npos &&
                      frames.find("\"id\":\"span-only:1\"")!=std::string::npos &&
                      frames.find("\"body\":\"other-body\"")!=std::string::npos,
                      "schema2 displays both span-only dictionary bodies");
            }
            check(frames.find("\"action\":\"display\"")!=std::string::npos,
                  "span-only navigation is harmless and leaves the helper usable");
            if(correctionSpanNoRootAck || correctionSpanBadRootAck || correctionSpanLateRootAck || correctionSpanCancel) {
                check(frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("span-linked-body")==std::string::npos,
                      "unacknowledged, invalid or delayed page application cannot authorize a link");
            } else if(correctionSpanLegacyViewer) {
                const auto navStart=frames.find("\"action\":\"navigation\"");
                const auto navEnd=navStart==std::string::npos?std::string::npos:
                    frames.find("\"dictionary\":",navStart);
                check(frames.find("span-linked-body")!=std::string::npos &&
                      frames.find("span-root-repeat-body")!=std::string::npos &&
                      navStart!=std::string::npos && navEnd!=std::string::npos &&
                      frames.substr(navStart,navEnd-navStart).find("\"applyAck\"")==std::string::npos,
                      "legacy viewer can repeat from the root but cannot authorize linked-page chaining");
            } else if(correctionSpanBadWord) {
                check(frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("span-linked-body")==std::string::npos,
                      "span-link forbidden characters cancel before worker request");
            } else if(correctionSpanMultiHop) {
                check(frames.find("span-linked-body")!=std::string::npos &&
                      frames.find("span-second-hop-body")!=std::string::npos &&
                      frames.find("\"requestToken\":\"schema2-two-hop\"")!=std::string::npos,
                      "the second hop is displayed after replaying the verified first hop");
            } else if(correctionSpanSupersede) {
                check(frames.find("span-linked-body")==std::string::npos &&
                      frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("\"requestToken\":\"supersede-new\"")!=std::string::npos,
                      "superseding click is canceled and the old asynchronous reply is not reflected");
            } else if(correctionSpanLinkEState) {
                check(frames.find("span-linked-body")==std::string::npos &&
                      frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("\"requestToken\":\"schema2-link\"")!=std::string::npos,
                      "type-27 E_STATE cancels the click and retires chain provenance");
            } else if(correctionSpanLinkOldWorker) {
                check(frames.find("span-linked-body")==std::string::npos &&
                      frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("\"requestToken\":\"schema2-link\"")!=std::string::npos &&
                      !escapeKeyObserved,
                      "old-worker type-27 E_REQUEST cancels the link, preserves input, and never synthesizes Escape");
            } else if(correctionSpanLinkStale) {
                check(frames.find("span-linked-body")==std::string::npos &&
                      frames.find("\"cancel\":true")!=std::string::npos &&
                      frames.find("\"requestToken\":\"schema2-link\"")!=std::string::npos,
                      "input generation change cancels the viewer action and drops the late result");
            } else check(frames.find("\"action\":\"navigation\"")!=std::string::npos &&
                  frames.find("span-linked-body")!=std::string::npos,
                  "span-only viewer link displays the linked dictionary body");
            std::ifstream starts(helperStarts,std::ios::binary);
            const std::string startCount((std::istreambuf_iterator<char>(starts)),{});
            check(startCount=="S","span-only link cancellation keeps the same viewer helper alive");
        } else if(correctionSpanFixture&&!correctionSpanFailure) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            if(insertQ26) {
                check(frames.find("\"insertCapability\":1")!=std::string::npos &&
                      frames.find("\"targetKind\":\"span\"")!=std::string::npos &&
                      frames.find("\"ordinal\":0")!=std::string::npos &&
                      frames.find("\"dictionaryId\":\"span-only:1\"")!=std::string::npos &&
                      frames.find("\"body\":\"correction-span-body\"")!=std::string::npos,
                      "type-26 span confirmation is capability-gated and uses its active span tab");
            } else {
                const auto firstDictionary=frames.find("\"id\":\"electronic:");
                check(firstDictionary!=std::string::npos &&
                      frames.find("\"id\":\"electronic:",firstDictionary+1)==std::string::npos,
                      "correction span display contains exactly one dictionary identity");
                check(frames.find("\"targetKind\":\"span\"")!=std::string::npos &&
                      frames.find("\"ordinal\":0")!=std::string::npos &&
                      frames.find("\"dictionaryId\":\"electronic:1\"")!=std::string::npos &&
                      frames.find("\"heading\":\"漢字\"")!=std::string::npos &&
                      frames.find("\"body\":\"correction-span-body\"")!=std::string::npos,
                      "validated correction span is shown as one plain-text dictionary entry");
            }
        } else if(correctionSpanFixture) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            if(correctionSpanAudio && (correctionAudioMissing||correctionAudioOtherId||correctionAudioMalformed))
                check(frames.find("\"action\":\"audio-chunk\"")==std::string::npos,
                      "incomplete or malformed correction audio never reaches the viewer");
            else
                check(frames.find("\"action\":\"display\"")==std::string::npos,
                      "invalid correction span reply never reaches the viewer");
        } else if(mode=="--explain" || mode=="--explain-dictionaries" ||
                  (explainTransient && !explainTransientMismatch)) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            check(frames.find("\"targetKind\":\"explain\"")!=std::string::npos &&
                  frames.find("\"scope\":\"explain\"")!=std::string::npos &&
                  frames.find("\"format\":\"explain\"")!=std::string::npos &&
                  frames.find("\"spans\":\"01\"")!=std::string::npos,
                  "correlated explanation query reaches independent viewer scope with UTF-16 spans");
            if(mode=="--explain-dictionaries") {
                check(frames.find("\"scope\":\"detail\"")!=std::string::npos,
                      "detail and explanation frames share the helper transport");
                std::ifstream starts(helperStarts,std::ios::binary);
                const std::string count((std::istreambuf_iterator<char>(starts)),{});
                check(count=="S","detail and explanation must start exactly one helper process");
            }
        } else if(explainUnsupported || explainUnknownError || explainSideEffect || explainTransientMismatch || explainStale) {
            std::ifstream stream(capture,std::ios::binary);
            const std::string frames((std::istreambuf_iterator<char>(stream)),{});
            check(frames.find("\"format\":\"explain\"")==std::string::npos,
                  "unsupported or stale explanation reply must not open the pane");
        }
        unlink(capture.c_str());
        if(stale||navigationStale||correctionSpanLinkStale||explainTransient||explainPermanentNegative)
            for(int fd:{readyPipe[0],readyPipe[1],gatePipe[0],gatePipe[1]}) close(fd);
        if(navigationPipe[0]>=0) close(navigationPipe[0]);
        if(homeWorkerPipe[0]>=0) close(homeWorkerPipe[0]);
        if(homeWorkerPipe[1]>=0) close(homeWorkerPipe[1]);
        if(homeReplayPipe[0]>=0) close(homeReplayPipe[0]);
        if(homeReplayPipe[1]>=0) close(homeReplayPipe[1]);
        if(endPipe[0]>=0) close(endPipe[0]);
        std::cout << "PASS optional detail helper / input isolation\n";
        return 0;
    } catch(const std::exception &e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
