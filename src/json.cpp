#include "json.h"

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>

namespace {

struct Parser {
    const std::wstring& src;
    size_t pos = 0;
    bool ok = true;
    std::wstring err;

    explicit Parser(const std::wstring& s) : src(s) {}

    void Fail(const wchar_t* msg) {
        if (!ok) return;
        ok = false;
        wchar_t buf[160];
        swprintf_s(buf, L"%s（偏移 %zu）", msg, pos);
        err = buf;
    }

    bool Eof() const { return pos >= src.size(); }
    wchar_t Peek() const { return pos < src.size() ? src[pos] : L'\0'; }

    void SkipWs() {
        while (pos < src.size()) {
            wchar_t c = src[pos];
            if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') ++pos;
            else break;
        }
    }

    bool Expect(wchar_t c) {
        SkipWs();
        if (Peek() != c) { Fail(L"缺少预期字符"); return false; }
        ++pos;
        return true;
    }

    bool ParseValue(Json* out) {
        SkipWs();
        if (Eof()) { Fail(L"内容意外结束"); return false; }
        wchar_t c = Peek();
        if (c == L'{') return ParseObject(out);
        if (c == L'[') return ParseArray(out);
        if (c == L'"') {
            std::wstring s;
            if (!ParseString(&s)) return false;
            *out = Json::MakeString(s);
            return true;
        }
        if (c == L't' || c == L'f') {
            if (src.compare(pos, 4, L"true") == 0) { pos += 4; *out = Json::MakeBool(true); return true; }
            if (src.compare(pos, 5, L"false") == 0) { pos += 5; *out = Json::MakeBool(false); return true; }
            Fail(L"非法字面量");
            return false;
        }
        if (c == L'n') {
            if (src.compare(pos, 4, L"null") == 0) { pos += 4; *out = Json(); return true; }
            Fail(L"非法字面量");
            return false;
        }
        return ParseNumber(out);
    }

    bool ParseNumber(Json* out) {
        size_t start = pos;
        if (Peek() == L'-') ++pos;

        // 整数部分：0 或 [1-9][0-9]*
        if (Eof() || !iswdigit(Peek())) { Fail(L"非法数值"); return false; }
        if (Peek() == L'0') {
            ++pos;
        } else {
            while (!Eof() && iswdigit(Peek())) ++pos;
        }

        // 小数部分：'.' 后必须至少一位数字
        if (Peek() == L'.') {
            ++pos;
            if (Eof() || !iswdigit(Peek())) { Fail(L"非法数值"); return false; }
            while (!Eof() && iswdigit(Peek())) ++pos;
        }

        // 指数部分：e/E 后可选符号，再至少一位数字
        if (Peek() == L'e' || Peek() == L'E') {
            ++pos;
            if (Peek() == L'+' || Peek() == L'-') ++pos;
            if (Eof() || !iswdigit(Peek())) { Fail(L"非法数值"); return false; }
            while (!Eof() && iswdigit(Peek())) ++pos;
        }

        std::wstring token = src.substr(start, pos - start);
        wchar_t* end = nullptr;
        double v = wcstod(token.c_str(), &end);
        if (end != token.c_str() + token.size()) { Fail(L"非法数值"); return false; }
        *out = Json::MakeNumber(v);
        return true;
    }

    bool ParseString(std::wstring* out) {
        if (!Expect(L'"')) return false;
        out->clear();
        while (true) {
            if (Eof()) { Fail(L"字符串未闭合"); return false; }
            wchar_t c = src[pos++];
            if (c == L'"') return true;
            if (c != L'\\') { *out += c; continue; }
            if (Eof()) { Fail(L"转义不完整"); return false; }
            wchar_t e = src[pos++];
            switch (e) {
                case L'"': *out += L'"'; break;
                case L'\\': *out += L'\\'; break;
                case L'/': *out += L'/'; break;
                case L'b': *out += L'\b'; break;
                case L'f': *out += L'\f'; break;
                case L'n': *out += L'\n'; break;
                case L'r': *out += L'\r'; break;
                case L't': *out += L'\t'; break;
                case L'u': {
                    unsigned cp = 0;
                    if (!ReadHex4(&cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        // 高代理项：尝试拼接后续低代理项
                        if (pos + 1 < src.size() && src[pos] == L'\\' && src[pos + 1] == L'u') {
                            pos += 2;
                            unsigned lo = 0;
                            if (!ReadHex4(&lo)) return false;
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                // wchar_t 为 16 位，按 UTF-16 代理对原样写入
                                *out += (wchar_t)cp;
                                *out += (wchar_t)lo;
                                break;
                            }
                            *out += (wchar_t)cp;
                            *out += (wchar_t)lo;
                            break;
                        }
                    }
                    *out += (wchar_t)cp;
                    break;
                }
                default: Fail(L"未知转义"); return false;
            }
        }
    }

    bool ReadHex4(unsigned* out) {
        if (pos + 4 > src.size()) { Fail(L"\\u 转义长度不足"); return false; }
        unsigned v = 0;
        for (int i = 0; i < 4; ++i) {
            wchar_t c = src[pos + i];
            int d;
            if (c >= L'0' && c <= L'9') d = c - L'0';
            else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
            else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
            else { Fail(L"\\u 转义含非法字符"); return false; }
            v = (v << 4) | (unsigned)d;
        }
        pos += 4;
        *out = v;
        return true;
    }

    bool ParseArray(Json* out) {
        if (!Expect(L'[')) return false;
        *out = Json::MakeArray();
        SkipWs();
        if (Peek() == L']') { ++pos; return true; }
        while (true) {
            Json item;
            if (!ParseValue(&item)) return false;
            out->Push(item);
            SkipWs();
            if (Peek() == L',') { ++pos; continue; }
            if (Peek() == L']') { ++pos; return true; }
            Fail(L"数组缺少分隔符");
            return false;
        }
    }

    bool ParseObject(Json* out) {
        if (!Expect(L'{')) return false;
        *out = Json::MakeObject();
        SkipWs();
        if (Peek() == L'}') { ++pos; return true; }
        while (true) {
            SkipWs();
            std::wstring key;
            if (!ParseString(&key)) return false;
            if (!Expect(L':')) return false;
            Json value;
            if (!ParseValue(&value)) return false;
            out->Set(key.c_str(), value);
            SkipWs();
            if (Peek() == L',') { ++pos; continue; }
            if (Peek() == L'}') { ++pos; return true; }
            Fail(L"对象缺少分隔符");
            return false;
        }
    }
};

void EscapeTo(const std::wstring& s, std::wstring* out) {
    out->push_back(L'"');
    for (wchar_t c : s) {
        switch (c) {
            case L'"': *out += L"\\\""; break;
            case L'\\': *out += L"\\\\"; break;
            case L'\b': *out += L"\\b"; break;
            case L'\f': *out += L"\\f"; break;
            case L'\n': *out += L"\\n"; break;
            case L'\r': *out += L"\\r"; break;
            case L'\t': *out += L"\\t"; break;
            default:
                if (c < 0x20) {
                    wchar_t buf[8];
                    swprintf_s(buf, L"\\u%04x", (unsigned)c);
                    *out += buf;
                } else {
                    out->push_back(c);
                }
        }
    }
    out->push_back(L'"');
}

}  // namespace

const Json* Json::Find(const wchar_t* key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& kv : object_) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

std::wstring Json::Str(const wchar_t* key, const std::wstring& def) const {
    const Json* v = Find(key);
    return (v && v->type_ == Type::String) ? v->str_ : def;
}

double Json::Num(const wchar_t* key, double def) const {
    const Json* v = Find(key);
    return (v && v->type_ == Type::Number) ? v->num_ : def;
}

bool Json::Bool(const wchar_t* key, bool def) const {
    const Json* v = Find(key);
    return (v && v->type_ == Type::Bool) ? v->bool_ : def;
}

const Json* Json::Array(const wchar_t* key) const {
    const Json* v = Find(key);
    return (v && v->type_ == Type::Array) ? v : nullptr;
}

Json Json::MakeObject() {
    Json j;
    j.type_ = Type::Object;
    return j;
}

Json Json::MakeArray() {
    Json j;
    j.type_ = Type::Array;
    return j;
}

Json Json::MakeString(const std::wstring& s) {
    Json j;
    j.type_ = Type::String;
    j.str_ = s;
    return j;
}

Json Json::MakeNumber(double v) {
    Json j;
    j.type_ = Type::Number;
    j.num_ = v;
    return j;
}

Json Json::MakeBool(bool v) {
    Json j;
    j.type_ = Type::Bool;
    j.bool_ = v;
    return j;
}

void Json::Set(const wchar_t* key, const Json& v) {
    if (type_ != Type::Object) { type_ = Type::Object; }
    for (auto& kv : object_) {
        if (kv.first == key) { kv.second = v; return; }
    }
    object_.emplace_back(key, v);
}

void Json::SetString(const wchar_t* key, const std::wstring& v) { Set(key, MakeString(v)); }
void Json::SetNumber(const wchar_t* key, double v) { Set(key, MakeNumber(v)); }
void Json::SetBool(const wchar_t* key, bool v) { Set(key, MakeBool(v)); }

void Json::Push(const Json& v) {
    if (type_ != Type::Array) type_ = Type::Array;
    array_.push_back(v);
}

Json Json::Parse(const std::wstring& text, std::wstring* error) {
    Parser p(text);
    Json root;
    if (!p.ParseValue(&root)) {
        if (error) *error = p.err;
        return Json();
    }
    p.SkipWs();
    if (!p.Eof()) {
        if (error) *error = L"根节点后存在多余内容";
        return Json();
    }
    return root;
}

void Json::DumpTo(std::wstring* out, int indent, int level) const {
    auto newline = [&](int lv) {
        if (indent <= 0) return;
        out->push_back(L'\n');
        out->append((size_t)(lv * indent), L' ');
    };

    switch (type_) {
        case Type::Null: *out += L"null"; break;
        case Type::Bool: *out += bool_ ? L"true" : L"false"; break;
        case Type::Number: {
            wchar_t buf[64];
            if (num_ == std::floor(num_) && std::fabs(num_) < 1e15) {
                swprintf_s(buf, L"%.0f", num_);
            } else {
                swprintf_s(buf, L"%.6g", num_);
            }
            *out += buf;
            break;
        }
        case Type::String: EscapeTo(str_, out); break;
        case Type::Array: {
            if (array_.empty()) { *out += L"[]"; break; }
            *out += L'[';
            for (size_t i = 0; i < array_.size(); ++i) {
                if (i) *out += L',';
                newline(level + 1);
                array_[i].DumpTo(out, indent, level + 1);
            }
            newline(level);
            *out += L']';
            break;
        }
        case Type::Object: {
            if (object_.empty()) { *out += L"{}"; break; }
            *out += L'{';
            for (size_t i = 0; i < object_.size(); ++i) {
                if (i) *out += L',';
                newline(level + 1);
                EscapeTo(object_[i].first, out);
                *out += indent > 0 ? L": " : L":";
                object_[i].second.DumpTo(out, indent, level + 1);
            }
            newline(level);
            *out += L'}';
            break;
        }
    }
}

std::wstring Json::Dump(int indent) const {
    std::wstring out;
    DumpTo(&out, indent, 0);
    return out;
}
