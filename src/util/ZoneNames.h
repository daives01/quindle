#pragma once

#include <cstdint>

// IANA zone names by the row of the table in Timezones.cpp that has their rule, from the system's
// tz database. Zones whose rule is in no row are left out.
struct ZoneNames {
  uint8_t index;
  const char* names;  // each followed by a space
};

inline constexpr ZoneNames ZONE_NAMES[] = {
    {0, "Pacific/Midway Pacific/Niue Pacific/Pago_Pago Pacific/Samoa "},         // Midway
    {1, "Pacific/Honolulu Pacific/Johnston Pacific/Rarotonga Pacific/Tahiti "},  // Honolulu
    {2,
     "America/Anchorage America/Juneau America/Metlakatla America/Nome America/Sitka America/Yakutat "},  // Anchorage
    {3, "America/Ensenada America/Los_Angeles America/Santa_Isabel America/Tijuana "},  // Los Angeles / Vancouver
    {4, "America/Boise America/Cambridge_Bay America/Ciudad_Juarez America/Denver America/Shiprock "},  // Denver /
                                                                                                        // Edmonton
    {5,
     "America/Creston America/Dawson America/Dawson_Creek America/Fort_Nelson America/Hermosillo America/Mazatlan "
     "America/Phoenix America/Vancouver America/Whitehorse "},  // Phoenix
    {6,
     "America/Chicago America/Indiana/Knox America/Indiana/Tell_City America/Knox_IN America/Matamoros "
     "America/Menominee America/North_Dakota/Beulah America/North_Dakota/Center America/North_Dakota/New_Salem "
     "America/Ojinaga America/Rankin_Inlet America/Resolute "},  // Chicago / Winnipeg
    {7,
     "America/Bahia_Banderas America/Belize America/Chihuahua America/Costa_Rica America/Edmonton America/El_Salvador "
     "America/Guatemala America/Inuvik America/Managua America/Merida America/Mexico_City America/Monterrey "
     "America/Regina America/Swift_Current America/Tegucigalpa America/Yellowknife Pacific/Galapagos "},  // Mexico City
    {8,
     "America/Detroit America/Fort_Wayne America/Grand_Turk America/Indiana/Indianapolis America/Indiana/Marengo "
     "America/Indiana/Petersburg America/Indiana/Vevay America/Indiana/Vincennes America/Indiana/Winamac "
     "America/Indianapolis America/Iqaluit America/Kentucky/Louisville America/Kentucky/Monticello America/Louisville "
     "America/Montreal America/Nassau America/New_York America/Nipigon America/Pangnirtung America/Port-au-Prince "
     "America/Thunder_Bay America/Toronto "},  // New York / Toronto
    {9,
     "America/Atikokan America/Bogota America/Cancun America/Cayman America/Coral_Harbour America/Eirunepe "
     "America/Guayaquil America/Jamaica America/Lima America/Panama America/Porto_Acre America/Rainy_River "
     "America/Rio_Branco America/Winnipeg "},  // Bogota / Lima
    {10,
     "America/Glace_Bay America/Goose_Bay America/Halifax America/Moncton America/Thule Atlantic/Bermuda "},  // Halifax
    {11,
     "America/Anguilla America/Antigua America/Aruba America/Barbados America/Blanc-Sablon America/Boa_Vista "
     "America/Campo_Grande America/Caracas America/Cuiaba America/Curacao America/Dominica America/Grenada "
     "America/Guadeloupe America/Guyana America/Kralendijk America/La_Paz America/Lower_Princes America/Manaus "
     "America/Marigot America/Martinique America/Montserrat America/Port_of_Spain America/Porto_Velho "
     "America/Puerto_Rico America/Santo_Domingo America/St_Barthelemy America/St_Kitts America/St_Lucia "
     "America/St_Thomas America/St_Vincent America/Tortola America/Virgin "},  // Caracas / La Paz
    {12, "America/Santiago "},                                                 // Santiago
    {13, "America/St_Johns "},                                                 // St. John's
    {14,
     "America/Araguaina America/Argentina/Buenos_Aires America/Argentina/Catamarca America/Argentina/ComodRivadavia "
     "America/Argentina/Cordoba America/Argentina/Jujuy America/Argentina/La_Rioja America/Argentina/Mendoza "
     "America/Argentina/Rio_Gallegos America/Argentina/Salta America/Argentina/San_Juan America/Argentina/San_Luis "
     "America/Argentina/Tucuman America/Argentina/Ushuaia America/Asuncion America/Bahia America/Belem "
     "America/Buenos_Aires America/Catamarca America/Cayenne America/Cordoba America/Coyhaique America/Fortaleza "
     "America/Jujuy America/Maceio America/Mendoza America/Montevideo America/Paramaribo America/Punta_Arenas "
     "America/Recife America/Rosario America/Santarem America/Sao_Paulo Antarctica/Palmer Antarctica/Rothera "
     "Atlantic/Stanley "},     // Buenos Aires / Montevideo
    {16, "Atlantic/Azores "},  // Azores
    {17,
     "Africa/Abidjan Africa/Accra Africa/Bamako Africa/Banjul Africa/Bissau Africa/Casablanca Africa/Conakry "
     "Africa/Dakar Africa/El_Aaiun Africa/Freetown Africa/Lome Africa/Monrovia Africa/Nouakchott Africa/Ouagadougou "
     "Africa/Sao_Tome Africa/Timbuktu America/Danmarkshavn Atlantic/Reykjavik Atlantic/St_Helena "},  // UTC
    {18,
     "Atlantic/Canary Atlantic/Faeroe Atlantic/Faroe Atlantic/Madeira Europe/Belfast Europe/Dublin Europe/Guernsey "
     "Europe/Isle_of_Man Europe/Jersey Europe/Lisbon Europe/London "},  // London / Dublin / Lisbon
    {19,
     "Africa/Ceuta Arctic/Longyearbyen Atlantic/Jan_Mayen Europe/Amsterdam Europe/Andorra Europe/Belgrade "
     "Europe/Berlin Europe/Bratislava Europe/Brussels Europe/Budapest Europe/Busingen Europe/Copenhagen "
     "Europe/Gibraltar Europe/Ljubljana Europe/Luxembourg Europe/Madrid Europe/Malta Europe/Monaco Europe/Oslo "
     "Europe/Paris Europe/Podgorica Europe/Prague Europe/Rome Europe/San_Marino Europe/Sarajevo Europe/Skopje "
     "Europe/Stockholm Europe/Tirane Europe/Vaduz Europe/Vatican Europe/Vienna Europe/Warsaw Europe/Zagreb "
     "Europe/Zurich "},  // Berlin / Paris / Madrid / Rome
    {20,
     "Africa/Algiers Africa/Bangui Africa/Brazzaville Africa/Douala Africa/Kinshasa Africa/Lagos Africa/Libreville "
     "Africa/Luanda Africa/Malabo Africa/Ndjamena Africa/Niamey Africa/Porto-Novo Africa/Tunis "},  // Lagos / Algiers
    {21,
     "Asia/Famagusta Asia/Nicosia Europe/Athens Europe/Bucharest Europe/Chisinau Europe/Helsinki Europe/Kiev "
     "Europe/Kyiv Europe/Mariehamn Europe/Nicosia Europe/Riga Europe/Sofia Europe/Tallinn Europe/Tiraspol "
     "Europe/Uzhgorod Europe/Vilnius Europe/Zaporozhye "},  // Athens / Helsinki / Kyiv
    {22, "Africa/Cairo "},                                  // Cairo
    {23, "Asia/Jerusalem Asia/Tel_Aviv "},                  // Jerusalem
    {24,
     "Africa/Blantyre Africa/Bujumbura Africa/Gaborone Africa/Harare Africa/Johannesburg Africa/Juba Africa/Khartoum "
     "Africa/Kigali Africa/Lubumbashi Africa/Lusaka Africa/Maputo Africa/Maseru Africa/Mbabane Africa/Tripoli "
     "Africa/Windhoek Europe/Kaliningrad "},  // Johannesburg
    {25,
     "Africa/Addis_Ababa Africa/Asmara Africa/Asmera Africa/Dar_es_Salaam Africa/Djibouti Africa/Kampala "
     "Africa/Mogadishu Africa/Nairobi Antarctica/Syowa Asia/Aden Asia/Amman Asia/Baghdad Asia/Bahrain Asia/Damascus "
     "Asia/Istanbul Asia/Kuwait Asia/Qatar Asia/Riyadh Europe/Istanbul Europe/Kirov Europe/Minsk Europe/Moscow "
     "Europe/Simferopol Europe/Volgograd Indian/Antananarivo Indian/Comoro Indian/Mayotte "},  // Moscow / Istanbul /
                                                                                               // Riyadh
    {27, "Asia/Tehran "},                                                                      // Tehran
    {28,
     "Asia/Baku Asia/Dubai Asia/Muscat Asia/Tbilisi Asia/Yerevan Europe/Astrakhan Europe/Samara Europe/Saratov "
     "Europe/Ulyanovsk Indian/Mahe Indian/Mauritius Indian/Reunion "},  // Dubai / Tbilisi
    {29, "Asia/Kabul "},                                                // Kabul
    {30,
     "Antarctica/Mawson Antarctica/Vostok Asia/Almaty Asia/Aqtau Asia/Aqtobe Asia/Ashgabat Asia/Ashkhabad Asia/Atyrau "
     "Asia/Dushanbe Asia/Karachi Asia/Oral Asia/Qostanay Asia/Qyzylorda Asia/Samarkand Asia/Tashkent "
     "Asia/Yekaterinburg Indian/Kerguelen Indian/Maldives "},  // Karachi / Tashkent
    {31, "Asia/Calcutta Asia/Colombo Asia/Kolkata "},          // India / Colombo
    {32, "Asia/Kathmandu Asia/Katmandu "},                     // Kathmandu
    {33,
     "Asia/Bishkek Asia/Dacca Asia/Dhaka Asia/Kashgar Asia/Omsk Asia/Thimbu Asia/Thimphu Asia/Urumqi "
     "Indian/Chagos "},                              // Dhaka / Almaty
    {34, "Asia/Rangoon Asia/Yangon Indian/Cocos "},  // Yangon
    {35,
     "Antarctica/Davis Asia/Bangkok Asia/Barnaul Asia/Ho_Chi_Minh Asia/Hovd Asia/Jakarta Asia/Krasnoyarsk "
     "Asia/Novokuznetsk Asia/Novosibirsk Asia/Phnom_Penh Asia/Pontianak Asia/Saigon Asia/Tomsk Asia/Vientiane "
     "Indian/Christmas "},  // Bangkok / Jakarta / Hanoi
    {36,
     "Antarctica/Casey Asia/Brunei Asia/Choibalsan Asia/Chongqing Asia/Chungking Asia/Harbin Asia/Hong_Kong "
     "Asia/Irkutsk Asia/Kuala_Lumpur Asia/Kuching Asia/Macao Asia/Macau Asia/Makassar Asia/Manila Asia/Shanghai "
     "Asia/Singapore Asia/Taipei Asia/Ujung_Pandang Asia/Ulaanbaatar Asia/Ulan_Bator Australia/Perth "
     "Australia/West "},  // China / Hong Kong / Taipei
    {39,
     "Asia/Chita Asia/Dili Asia/Jayapura Asia/Khandyga Asia/Pyongyang Asia/Seoul Asia/Tokyo Asia/Yakutsk "
     "Pacific/Palau "},                                                                      // Tokyo / Seoul
    {40, "Australia/Darwin Australia/North "},                                               // Darwin
    {41, "Australia/Adelaide Australia/Broken_Hill Australia/South Australia/Yancowinna "},  // Adelaide
    {42,
     "Antarctica/DumontDUrville Asia/Ust-Nera Asia/Vladivostok Australia/Brisbane Australia/Lindeman "
     "Australia/Queensland Pacific/Chuuk Pacific/Guam Pacific/Port_Moresby Pacific/Saipan Pacific/Truk "
     "Pacific/Yap "},  // Brisbane / Guam
    {43,
     "Antarctica/Macquarie Australia/ACT Australia/Canberra Australia/Currie Australia/Hobart Australia/Melbourne "
     "Australia/NSW Australia/Sydney Australia/Tasmania Australia/Victoria "},  // Sydney / Melbourne
    {44,
     "Asia/Magadan Asia/Sakhalin Asia/Srednekolymsk Pacific/Bougainville Pacific/Efate Pacific/Guadalcanal "
     "Pacific/Kosrae Pacific/Noumea Pacific/Pohnpei Pacific/Ponape "},   // Honiara / Noumea
    {45, "Antarctica/McMurdo Antarctica/South_Pole Pacific/Auckland "},  // Auckland
    {46,
     "Asia/Anadyr Asia/Kamchatka Pacific/Fiji Pacific/Funafuti Pacific/Kwajalein Pacific/Majuro Pacific/Nauru "
     "Pacific/Tarawa Pacific/Wake Pacific/Wallis "},                                           // Fiji
    {47, "Pacific/Apia Pacific/Enderbury Pacific/Fakaofo Pacific/Kanton Pacific/Tongatapu "},  // Nuku'alofa
    {48, "Pacific/Kiritimati "},                                                               // Kiritimati
    {54, "Pacific/Marquesas "},                                                                // UTC-09:30
    {55, "Pacific/Gambier "},                                                                  // UTC-09:00
    {57, "Pacific/Pitcairn "},                                                                 // UTC-08:00
    {69, "America/Noronha Atlantic/South_Georgia "},                                           // UTC-02:00
    {71, "Atlantic/Cape_Verde "},                                                              // UTC-01:00
    {91, "Australia/Eucla "},                                                                  // UTC+08:45
};
