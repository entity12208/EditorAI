#pragma once
#include <cctype>
#include <string>
#include <string_view>
#include <sstream>
#include <iomanip>
#include <locale>
#include <cmath>

namespace editorai::gameplay {
// A successful intended replay and deliberately wrong controls are separate
// observations; their outcomes must not be conflated by a style reviewer.
template<class Session>
std::string intendedReviewContext(Session const& s,bool retainedScoreMatches) {
    bool usable=s.traceRevision==s.draftRevision&&!s.traceActive&&!s.traceDied&&!s.traceReset&&
        !s.traceTruncated&&!s.traceDamageIgnored&&!s.traceDiagnostic&&retainedScoreMatches&&!s.playTrace.empty();
    if(!usable)return "CURRENT INTENDED ATTEMPT: no usable current matched replay is supplied. Do not turn a diagnostic/failure into intended-route approval.\n";
    auto const& last=s.playTrace.back();
    if(!std::isfinite(s.traceTime)||!std::isfinite(last.x)||!std::isfinite(last.y))return "CURRENT INTENDED ATTEMPT: invalid native observation; do not invent successful traversal.\n";
    static constexpr char const* modes[]={"cube","ship","ball","UFO","wave","robot","spider","swing"};
    std::ostringstream out;out.imbue(std::locale::classic());out<<std::fixed<<std::setprecision(3);
    out<<"CURRENT INTENDED ATTEMPT: revision "<<s.traceRevision<<", matched retained score, observed "<<s.traceTime
        <<"s with no sampled death, reset, truncation or ignored damage. Final player center ("<<last.x<<","<<last.y
        <<"), mode="<<(last.mode>=0&&last.mode<8?modes[last.mode]:"unknown")<<". This is interval evidence, not a standalone clear.\n"
        <<"CONSTANT-CONTROL RESULTS BELOW ARE SEPARATE DIAGNOSTIC ATTEMPTS. Their deaths do not mean the intended replay failed. Do not ask to make deliberately wrong controls survive. Assess actual readability without inventing an intended-route failure.\n";
    return out.str();
}
enum class ReviewDecision { Missing, Unavailable, Reviewed, Revise };
// A style review is advisory evidence about the seen gameplay, not a rating.
// Keep its scope tied to geometry, intent AND requested native views. Unknown
// responses/unavailable providers never become an accidental approval.
class StyleReview {
    std::string m_intent,m_views,m_feedback;
    ReviewDecision m_decision=ReviewDecision::Missing;
public:
    static ReviewDecision classify(std::string_view feedback) {
        auto first=feedback.find_first_not_of(" \t\r\n#*`_");
        if(first==std::string_view::npos)return ReviewDecision::Unavailable;
        std::string token;
        for(size_t i=first;i<feedback.size()&&std::isalpha(static_cast<unsigned char>(feedback[i]));++i)
            token+=char(std::toupper(static_cast<unsigned char>(feedback[i])));
        if(token=="REVISE")return ReviewDecision::Revise;
        if(token=="REVIEWED")return ReviewDecision::Reviewed;
        return ReviewDecision::Unavailable;
    }
    bool needs(std::string const& intent,std::string const& views) const {
        return intent!=m_intent||views!=m_views||m_decision==ReviewDecision::Missing||m_decision==ReviewDecision::Unavailable;
    }
    bool remember(std::string intent,std::string views,std::string feedback,std::string const& currentIntent) {
        if(intent!=currentIntent||feedback.size()>6000)return false;
        m_intent=std::move(intent);m_views=std::move(views);m_decision=classify(feedback);m_feedback=std::move(feedback);return true;
    }
    std::string feedback(std::string const& intent) const {return intent==m_intent?m_feedback:std::string();}
    std::string issues(std::string const& intent) const {
        if(intent!=m_intent||m_decision==ReviewDecision::Missing||m_decision==ReviewDecision::Unavailable)
            return "No current gameplay style review. Run a full intended native replay with views covering teaching/recall or flow transitions; the focused reviewer needs actual evidence.\n";
        if(m_decision==ReviewDecision::Revise)return "Gameplay style review found a concrete unresolved issue:\n"+m_feedback+"\nRepair the requested gameplay/cues and replay; a successful input schedule alone cannot resolve this.\n";
        return {};
    }
};
}
