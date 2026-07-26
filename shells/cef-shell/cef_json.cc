#include "cef_json.h"

#include <limits>

namespace aw::shells::cef
{
  namespace
  {
    CefRefPtr<CefDictionaryValue> JsonToCefDict(const nlohmann::json &value);
    CefRefPtr<CefListValue> JsonToCefList(const nlohmann::json &value);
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
      // is_number_integer() is also true for unsigned values, so read via
      // uint64_t there to keep values above INT64_MAX from going negative.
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
      }
      else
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
  } // namespace

} // namespace aw::shells::cef
