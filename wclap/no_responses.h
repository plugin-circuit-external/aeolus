// The editor shows the names of the responses, but doesn't play them.
#pragma once

namespace BinaryData
{
#define AEOLUS_NO_RESPONSE(name) inline constexpr const char* name = nullptr; inline constexpr int name##Size = 0;
AEOLUS_NO_RESPONSE (york_council_chamber_wav)
AEOLUS_NO_RESPONSE (st_laurentius_molenbeek_wav)
AEOLUS_NO_RESPONSE (st_andrews_church_wav)
AEOLUS_NO_RESPONSE (st_georges_far_wav)
AEOLUS_NO_RESPONSE (lady_chapel_stalbans_wav)
AEOLUS_NO_RESPONSE (_1st_baptist_nashville_balcony_wav)
AEOLUS_NO_RESPONSE (elveden_hall_suffolk_england_wav)
AEOLUS_NO_RESPONSE (r1_nuclear_reactor_hall_wav)
AEOLUS_NO_RESPONSE (york_uni_sportscentre_wav)
AEOLUS_NO_RESPONSE (york_minster_wav)
#undef AEOLUS_NO_RESPONSE
}
