#include "util/json.h"

#include <limits>

namespace aw::util
{

  nlohmann::json ParseJsonOrThrow(std::string_view s)
  {
    return nlohmann::json::parse(s.begin(), s.end());
  }

  static CefRefPtr<CefDictionaryValue> JsonToCefDict(const nlohmann::json &j);
  static CefRefPtr<CefListValue> JsonToCefList(const nlohmann::json &j);

  CefRefPtr<CefValue> JsonToCefValue(const nlohmann::json &j)
  {
    auto v = CefValue::Create();

    if (j.is_null())
    {
      v->SetNull();
      return v;
    }
    if (j.is_boolean())
    {
      v->SetBool(j.get<bool>());
      return v;
    }
    if (j.is_number_integer())
    {
      const auto n = j.get<int64_t>();
      if (n >= std::numeric_limits<int32_t>::min() &&
          n <= std::numeric_limits<int32_t>::max())
      {
        v->SetInt(static_cast<int>(n));
      }
      else
      {
        v->SetDouble(static_cast<double>(n));
      }
      return v;
    }
    if (j.is_number_unsigned())
    {
      const auto n = j.get<uint64_t>();
      if (n <= static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
      {
        v->SetInt(static_cast<int>(n));
      }
      else
      {
        v->SetDouble(static_cast<double>(n));
      }
      return v;
    }
    if (j.is_number_float())
    {
      v->SetDouble(j.get<double>());
      return v;
    }
    if (j.is_string())
    {
      v->SetString(j.get<std::string>());
      return v;
    }
    if (j.is_object())
    {
      v->SetDictionary(JsonToCefDict(j));
      return v;
    }
    if (j.is_array())
    {
      v->SetList(JsonToCefList(j));
      return v;
    }

    v->SetNull();
    return v;
  }

  static CefRefPtr<CefDictionaryValue> JsonToCefDict(const nlohmann::json &j)
  {
    auto dict = CefDictionaryValue::Create();
    for (auto it = j.begin(); it != j.end(); ++it)
    {
      dict->SetValue(it.key(), JsonToCefValue(it.value()));
    }
    return dict;
  }

  static CefRefPtr<CefListValue> JsonToCefList(const nlohmann::json &j)
  {
    auto list = CefListValue::Create();
    int idx = 0;
    for (const auto &item : j)
    {
      list->SetValue(idx++, JsonToCefValue(item));
    }
    return list;
  }

  static nlohmann::json CefDictToJson(CefRefPtr<CefDictionaryValue> dict);
  static nlohmann::json CefListToJson(CefRefPtr<CefListValue> list);

  nlohmann::json CefValueToJson(CefRefPtr<CefValue> v)
  {
    if (!v)
    {
      return nullptr;
    }
    switch (v->GetType())
    {
    case VTYPE_NULL:
      return nullptr;
    case VTYPE_BOOL:
      return v->GetBool();
    case VTYPE_INT:
      return v->GetInt();
    case VTYPE_DOUBLE:
      return v->GetDouble();
    case VTYPE_STRING:
      return v->GetString().ToString();
    case VTYPE_DICTIONARY:
      return CefDictToJson(v->GetDictionary());
    case VTYPE_LIST:
      return CefListToJson(v->GetList());
    case VTYPE_BINARY:
    case VTYPE_INVALID:
    default:
      return nullptr;
    }
  }

  static nlohmann::json CefDictToJson(CefRefPtr<CefDictionaryValue> dict)
  {
    nlohmann::json out = nlohmann::json::object();
    CefDictionaryValue::KeyList keys;
    dict->GetKeys(keys);
    for (const auto &key : keys)
    {
      out[key.ToString()] = CefValueToJson(dict->GetValue(key));
    }
    return out;
  }

  static nlohmann::json CefListToJson(CefRefPtr<CefListValue> list)
  {
    nlohmann::json out = nlohmann::json::array();
    const auto size = list->GetSize();

    auto &arr = out.get_ref<nlohmann::json::array_t &>();
    arr.reserve(static_cast<size_t>(size));

    for (size_t i = 0; i < size; i++)
    {
      out.push_back(CefValueToJson(list->GetValue(i)));
    }
    return out;
  }

} // namespace aw::util
