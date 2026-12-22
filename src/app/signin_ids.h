// signin_ids.h - who Vanguard is at Discord and Google, for "Continue with ...". These are public names, not
// passwords. Google also wants a "client secret" from desktop programs; it stays out of the published source,
// in signin_private.h.
#pragma once

// discord.com/developers > the application > OAuth2 > Client ID
#define VG_DISCORD_SIGNIN_ID "1585021503064244265"

#if __has_include("signin_private.h")
#include "signin_private.h"
#else
#define VG_GOOGLE_SIGNIN_ID ""
#define VG_GOOGLE_SIGNIN_SECRET ""
#endif
