// json.h —— 轻量 JSON DOM（无第三方依赖）
// 仅覆盖配置文件所需的子集：null / bool / number / string / array / object。
// 解析器为递归下降，支持 \uXXXX 转义与 UTF-16 代理对；序列化输出 UTF-8 文本。
#pragma once

#include <string>
#include <utility>
#include <vector>

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;

    Type type() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsObject() const { return type_ == Type::Object; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsString() const { return type_ == Type::String; }
    bool IsNumber() const { return type_ == Type::Number; }

    // ---- 对象读取（键不存在时返回默认值 / nullptr）----
    const Json* Find(const wchar_t* key) const;
    std::wstring Str(const wchar_t* key, const std::wstring& def = L"") const;
    double Num(const wchar_t* key, double def = 0.0) const;
    bool Bool(const wchar_t* key, bool def = false) const;
    const Json* Array(const wchar_t* key) const;

    // ---- 数组读取 ----
    const std::vector<Json>& Items() const { return array_; }
    size_t size() const { return array_.size(); }

    // ---- 构造 ----
    static Json MakeObject();
    static Json MakeArray();
    static Json MakeString(const std::wstring& s);
    static Json MakeNumber(double v);
    static Json MakeBool(bool v);

    void Set(const wchar_t* key, const Json& v);      // 仅对 Object 生效
    void SetString(const wchar_t* key, const std::wstring& v);
    void SetNumber(const wchar_t* key, double v);
    void SetBool(const wchar_t* key, bool v);
    void Push(const Json& v);                          // 仅对 Array 生效

    // ---- 序列化 / 反序列化 ----
    static Json Parse(const std::wstring& text, std::wstring* error = nullptr);
    std::wstring Dump(int indent = 2) const;

private:
    void DumpTo(std::wstring* out, int indent, int level) const;

    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0.0;
    std::wstring str_;
    std::vector<Json> array_;
    std::vector<std::pair<std::wstring, Json>> object_;
};
