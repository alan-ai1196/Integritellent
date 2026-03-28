#include "cef_json.h"

#include <limits>

namespace aw::shells::cef
{
  namespace
  {
    CefRefPtr<CefDictionaryValue> JsonToCefDict(const nlohmann::json &value);
    CefRefPtr<CefListValue> JsonToCefList(const nlohmann::json &value);
    nlohmann::json CefDictToJson(CefRefPtr<CefDictionaryValue> value);
    nlohmann::json CefListToJson(CefRefPtr<CefListValue> value);
  }

  CefRefPtr<CefValue> JsonToCefValue(const nlohmann::json &value)
  {
    auto out = CefValue::Create();
    if (value.is_null())
    {
      out->SetNull();
      return out;
    }
    if (value.is_boolean())
    {
      out->SetBool(value.get<bool>());
      return out;
    }
    if (value.is_number_integer())
    {
      const auto number = value.get<int64_t>();
      if (number >= std::numeric_limits<int32_t>::min() &&
          number <= std::numeric_limits<int32_t>::max())
      {
        out->SetInt(static_cast<int>(number));
      }
      else
      {
        out->SetDouble(static_cast<double>(number));
      }
      return out;
    }
    if (value.is_number_unsigned())
    {
      const auto number = value.get<uint64_t>();
      if (number <= static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
      {
        out->SetInt(static_cast<int>(number));
      }
      else
      {
        out->SetDouble(static_cast<double>(number));
      }
      return out;
    }
    if (value.is_number_float())
    {
      out->SetDouble(value.get<double>());
      return out;
    }
    if (value.is_string())
    {
      out->SetString(value.get<std::string>());
      return out;
    }
    if (value.is_object())
    {
      out->SetDictionary(JsonToCefDict(value));
      return out;
    }
    if (value.is_array())
    {
      out->SetList(JsonToCefList(value));
      return out;
    }
    out->SetNull();
    return out;
  }

  nlohmann::json CefValueToJson(CefRefPtr<CefValue> value)
  {
    if (!value)
    {
      return nullptr;
    }
    switch (value->GetType())
    {
    case VTYPE_NULL:
      return nullptr;
    case VTYPE_BOOL:
      return value->GetBool();
    case VTYPE_INT:
      return value->GetInt();
    case VTYPE_DOUBLE:
      return value->GetDouble();
    case VTYPE_STRING:
      return value->GetString().ToString();
    case VTYPE_DICTIONARY:
      return CefDictToJson(value->GetDictionary());
    case VTYPE_LIST:
      return CefListToJson(value->GetList());
    case VTYPE_BINARY:
    case VTYPE_INVALID:
    default:
      return nullptr;
    }
  }

  namespace
  {
    CefRefPtr<CefDictionaryValue> JsonToCefDict(const nlohmann::json &value)
    {
      auto dict = CefDictionaryValue::Create();
      for (auto it = value.begin(); it != value.end(); ++it)
      {
        dict->SetValue(it.key(), JsonToCefValue(it.value()));
      }
      return dict;
    }

    CefRefPtr<CefListValue> JsonToCefList(const nlohmann::json &value)
    {
      auto list = CefListValue::Create();
      int index = 0;
      for (const auto &item : value)
      {
        list->SetValue(index++, JsonToCefValue(item));
      }
      return list;
    }

    nlohmann::json CefDictToJson(CefRefPtr<CefDictionaryValue> value)
    {
      nlohmann::json out = nlohmann::json::object();
      CefDictionaryValue::KeyList keys;
      value->GetKeys(keys);
      for (const auto &key : keys)
      {
        out[key.ToString()] = CefValueToJson(value->GetValue(key));
      }
      return out;
    }

    nlohmann::json CefListToJson(CefRefPtr<CefListValue> value)
    {
      nlohmann::json out = nlohmann::json::array();
      const auto size = value->GetSize();
      auto &array = out.get_ref<nlohmann::json::array_t &>();
      array.reserve(static_cast<size_t>(size));
      for (size_t index = 0; index < size; ++index)
      {
        out.push_back(CefValueToJson(value->GetValue(index)));
      }
      return out;
    }
  } // namespace

} // namespace aw::shells::cef
