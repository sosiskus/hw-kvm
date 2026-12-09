#pragma once
#include <cctype>
#include <cstddef>
#include <string_view>

#include "consts.h"

class Validator
{
public:
  enum class Result
  {
    OK,
    EMPTY,    // KP1
    LENGTH,   // KP2
    FORMAT,   // KP3
    MISMATCH, // repeated password does not match
  };

  // LIE-01, LIE-04 and KON-01
  //   Lietotājvārds (simbolu virkne, 3-32 simboli: latīņu burti, cipari, „_”, „-”)
  //   Pārbauda obligātumu, garumu un atļautos simbolus. Ja nav atbilstības, izvada KP1, KP2 vai
  //   KP3.
  static Result username(std::string_view value)
  {
    auto r = checkLength(value, common::usernameMinLen, common::usernameMaxLen);
    if (r != Result::OK)
      return r;

    // check allowed characters
    for (char c : value)
      if (!std::isalnum(c) && c != '_' && c != '-')
        return Result::FORMAT;
    return Result::OK;
  }

  // LIE-01, LIE-04, KON-01
  //   Parole (simbolu virkne, 8-64 simboli)
  static Result password(std::string_view value)
  {
    return checkLength(value, common::passwordMinLen, common::passwordMaxLen);
  }

  // KON-01,KON-02
  //   Wi-Fi tīkla nosaukums (simbolu virkne, 1-32simboli)
  //   Pārbauda obligātumu un garumu. Ja nav atbilstības, izvada KP1 vai KP2.
  static Result wifiName(std::string_view value)
  {
    return checkLength(value, common::wifiNameMinLen, common::wifiNameMaxLen);
  }

  // KON-01, KON-02
  //   Wi-Fi tīkla parole (simbolu virkne, 8-63 simboli; tukša, ja tīkls nav aizsargāts)
  static Result wifiPass(std::string_view value)
  {
    if (value.empty())
      return Result::OK;
    return checkLength(value, common::wifiPassMinLen, common::wifiPassMaxLen);
  }

  // KON-04
  //   Jaunais nosaukums (simbolu virkne, 1-32 simboli: mazie latīņu burti, cipari un „-” nesākas un
  //   nebeidzas ar „-”)"
  //   Pārbauda obligātumu, garumu un formātu. Ja nav atbilstības, izvada KP1,
  //   KP2 vai KP3.
  static Result deviceName(std::string_view value)
  {
    auto r = checkLength(value, common::deviceNameMinLen, common::deviceNameMaxLen);
    if (r != Result::OK)
      return r;

    for (char c : value)
      if (!std::islower(c) && !std::isdigit(c) && c != '-')
        return Result::FORMAT;

    if (value.front() == '-' || value.back() == '-')
      return Result::FORMAT;
    return Result::OK;
  }

  // KON-01
  //   Pārbauda, vai abas administratora paroles sakrīt. Ja nesakrīt, izvada 1. kļūdas paziņojumu.
  static Result passwordsMatch(std::string_view pass, std::string_view pass2)
  {
    return pass == pass2 ? Result::OK : Result::MISMATCH;
  }

  // LIE-01, LIE-04
  static Result account(std::string_view user, std::string_view pass)
  {
    auto r = username(user);
    if (r != Result::OK)
      return r;
    return password(pass);
  }

  // KON-02
  static Result wifi(std::string_view name, std::string_view pass)
  {
    auto r = wifiName(name);
    if (r != Result::OK)
      return r;
    return wifiPass(pass);
  }

  // KON-01
  static Result firstConfig(
      std::string_view wifi_name, std::string_view wifi_pass, std::string_view admin_user,
      std::string_view admin_pass, std::string_view admin_pass2)
  {
    auto r = wifi(wifi_name, wifi_pass);
    if (r != Result::OK)
      return r;
    r = account(admin_user, admin_pass);
    if (r != Result::OK)
      return r;
    r = password(admin_pass2);
    if (r != Result::OK)
      return r;
    return passwordsMatch(admin_pass, admin_pass2);
  }

  // get error text from result code
  static std::string_view errorCode(Result result)
  {
    switch (result)
    {
    case Result::OK:
      return {};
    case Result::EMPTY:
      return common::errEmpty.data();
    case Result::MISMATCH:
      return common::errMismatch.data();
    case Result::LENGTH:
    case Result::FORMAT:
      return common::errInvalidInput.data();
    }
    return common::errUnknown.data();
  }

private:
  static Result checkLength(std::string_view value, size_t min, size_t max)
  {
    if (value.empty())
      return Result::EMPTY;
    if (value.size() < min || value.size() > max)
      return Result::LENGTH;
    return Result::OK;
  }
};
