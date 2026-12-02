#pragma once
#include <cctype>
#include <string>
namespace editorai {
inline std::string chatEndpoint(std::string url) {
    auto first=url.find_first_not_of(" \t\r\n");
    if(first==std::string::npos) return {};
    url.erase(0,first);
    url.erase(url.find_last_not_of(" \t\r\n")+1);
    while(!url.empty() && url.back()=='/') url.pop_back();
    auto separator=url.find_first_of("?#");
    std::string path=url.substr(0,separator);
    std::string suffix=separator==std::string::npos?"":url.substr(separator);
    while(!path.empty() && path.back()=='/') path.pop_back();
    if(path.ends_with("/chat/completions") || path.ends_with("/completions") ||
       path.ends_with("/messages")) return path+suffix;
    if(path.ends_with("/v1")) return path+"/chat/completions"+suffix;
    return path+"/v1/chat/completions"+suffix;
}
}
