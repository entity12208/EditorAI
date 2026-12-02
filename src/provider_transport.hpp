#pragma once
#include <matjson.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace editorai::transport {
inline std::vector<matjson::Value> const& items(matjson::Value const& value) {
    static const std::vector<matjson::Value> empty;
    return value.isArray() ? value.asArray().unwrap() : empty;
}

// GPT-6 reasoning with tools requires Responses on the direct OpenAI API.
// OpenRouter and custom servers keep their own advertised chat dialect.
inline bool responses(std::string_view provider, std::string_view model) {
    return provider == "openai" && model.starts_with("gpt-6");
}

inline matjson::Value responseRequest(matjson::Value const& chat) {
    auto body = matjson::Value::object();
    body["model"] = chat["model"];
    body["store"] = false;
    body["stream"] = false;
    body["include"] = std::vector<matjson::Value>{"reasoning.encrypted_content"};
    body["max_output_tokens"] = chat.contains("max_completion_tokens")
        ? chat["max_completion_tokens"] : chat["max_tokens"];
    auto input = matjson::Value::array();
    for (auto const& message : items(chat["messages"])) {
        auto role = message["role"].asString().unwrapOr("");
        if (role == "assistant" && message["_editorai_response_items"].isArray()) {
            // Replay encrypted reasoning, messages and function calls together,
            // in their original order. Reconstructing only calls loses state.
            for (auto const& item : items(message["_editorai_response_items"]))
                input.push(item);
            continue;
        }
        if (role == "tool") {
            input.push(matjson::makeObject({{"type", "function_call_output"},
                {"call_id", message["tool_call_id"]}, {"output", message["content"]}}));
            continue;
        }
        if (!message["content"].isNull()) {
            auto content = message["content"];
            if (content.isArray()) {
                auto parts = matjson::Value::array();
                for (auto const& part : items(content)) {
                    auto type = part["type"].asString().unwrapOr("");
                    if (type == "text")
                        parts.push(matjson::makeObject({{"type", "input_text"}, {"text", part["text"]}}));
                    else if (type == "image_url") {
                        auto image = matjson::makeObject({{"type", "input_image"},
                            {"image_url", part["image_url"]["url"]}});
                        if (part["image_url"].contains("detail")) image["detail"] = part["image_url"]["detail"];
                        parts.push(std::move(image));
                    }
                }
                content = std::move(parts);
            }
            input.push(matjson::makeObject({{"role", role}, {"content", content}}));
        }
        for (auto const& call : items(message["tool_calls"]))
            input.push(matjson::makeObject({{"type", "function_call"}, {"call_id", call["id"]},
                {"name", call["function"]["name"]}, {"arguments", call["function"]["arguments"]}}));
    }
    body["input"] = std::move(input);
    if (chat["tools"].isArray()) {
        auto tools = matjson::Value::array();
        for (auto const& entry : items(chat["tools"])) {
            auto tool = entry["function"];
            tool["type"] = "function";
            // EAI schemas intentionally contain optional fields.
            tool["strict"] = false;
            tools.push(std::move(tool));
        }
        body["tools"] = std::move(tools);
        body["tool_choice"] = "auto";
    }
    return body;
}

// Normalize only the transport envelope. The existing parser remains the
// single authority for tool arguments, final text and provider errors.
inline matjson::Value responseAsChat(matjson::Value const& response) {
    if (!response["output"].isArray()) return response;
    auto status = response["status"].asString().unwrapOr("");
    if (status == "failed" || status == "incomplete" || status == "cancelled") {
        auto reason = response["error"]["message"].asString().unwrapOr("");
        if (reason.empty()) reason = "OpenAI response " + status + ": " +
            response["incomplete_details"]["reason"].asString().unwrapOr("no complete output");
        return matjson::makeObject({{"error", matjson::makeObject({{"message", reason}})}});
    }
    auto message = matjson::Value::object();
    auto calls = matjson::Value::array();
    std::string text, summary;
    for (auto const& item : items(response["output"])) {
        auto type = item["type"].asString().unwrapOr("");
        if (type == "function_call") {
            calls.push(matjson::makeObject({{"id", item["call_id"]}, {"type", "function"},
                {"function", matjson::makeObject({{"name", item["name"]}, {"arguments", item["arguments"]}})}}));
        } else if (type == "message") {
            for (auto const& part : items(item["content"])) {
                if (part["type"].asString().unwrapOr("") == "output_text") text += part["text"].asString().unwrapOr("");
                if (part["type"].asString().unwrapOr("") == "refusal") text += part["refusal"].asString().unwrapOr("");
            }
        } else if (type == "reasoning") {
            for (auto const& part : items(item["summary"])) {
                if (!summary.empty()) summary += '\n';
                summary += part["text"].asString().unwrapOr("");
            }
        }
    }
    message["content"] = text;
    message["reasoning"] = summary;
    if (calls.size()) message["tool_calls"] = std::move(calls);
    return matjson::makeObject({{"choices", std::vector<matjson::Value>{matjson::makeObject({{"message", message}})}},
        {"_editorai_response_items", response["output"]}});
}
}
