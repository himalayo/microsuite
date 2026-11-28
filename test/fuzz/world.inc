// Written by test/fuzz/make_seeds.py: run it again rather than editing this. Included by test/fuzz/world.hpp alone.

// The saved hotel: its replies to the load, cut at \0, and each at \n into its items.
inline constexpr std::string_view SAVED{
    "Alice\012{\042salt\042: \04200000000000000000000000000000000\042, \042hash\042: \0421111111111111111"
    "111111111111111111111111111111111111111111111111\042, \042iterations\042: 1024}\012Carol\012{\042sal"
    "t\042: \04200000000000000000000000000000000\042, \042hash\042: \042111111111111111111111111111111111"
    "1111111111111111111111111111111\042, \042iterations\042: 1024}\000next_user\0124\012next_room\0122\012"
    "next_group\0122\012next_ticket\0122\012next_forum_thread\0122\012next_forum_post\0123\012next_pet\012"
    "6\012next_bot\0123\012next_market_offer\0122\0001:3\0121:0\0003:2\0125\0001\012{\042look\042: \042hd"
    "-180-1.ch-210-66\042, \042motto\042: \042\042, \042gender\042: \042F\042, \042home_room\042: 0, \042"
    "credits\042: 5000, \042pixels\042: 500, \042points\042: 50, \042respect_received\042: 0, \042respect"
    "_given\042: 0, \042respect_to_give\042: 3, \042pet_respect_to_give\042: 3, \042allow_name_change\042"
    ": false, \042rank\042: 1, \042achievement_score\042: 0, \042achievements\042: [], \042currencies\042"
    ": [[0, 500], [5, 50]], \042username\042: \042Alice\042, \042badges\042: [{\042id\042: 1, \042code\042"
    ": \042ACH_Test1\042, \042slot\042: 1}], \042items\042: [{\042id\042: 1013, \042definition\042: 113, "
    "\042extradata\042: \0420\042}, {\042id\042: 1015, \042definition\042: 115, \042extradata\042: \0420\042"
    "}, {\042id\042: 1017, \042definition\042: 117, \042extradata\042: \0420\042}, {\042id\042: 3000, \042"
    "definition\042: \042chair\042, \042extradata\042: \0420\042}, {\042id\042: 3001, \042definition\042:"
    " \042bed\042, \042extradata\042: \0420\042}, {\042id\042: 3002, \042definition\042: \042rug\042, \042"
    "extradata\042: \0420\042}, {\042id\042: 3003, \042definition\042: \042dice\042, \042extradata\042: \042"
    "0\042}, {\042id\042: 3004, \042definition\042: \042wheel\042, \042extradata\042: \0420\042}, {\042id"
    "\042: 3005, \042definition\042: \042helper\042, \042extradata\042: \0420\042}, {\042id\042: 3006, \042"
    "definition\042: \042magic\042, \042extradata\042: \0420\042}, {\042id\042: 3007, \042definition\042:"
    " \042lift\042, \042extradata\042: \0420\042}, {\042id\042: 3008, \042definition\042: \042toner\042, "
    "\042extradata\042: \0420\042}, {\042id\042: 3009, \042definition\042: \042dummy\042, \042extradata\042"
    ": \0420\042}, {\042id\042: 3010, \042definition\042: \042fgate\042, \042extradata\042: \0420\042}, {"
    "\042id\042: 3011, \042definition\042: \042adsbg\042, \042extradata\042: \0420\042}, {\042id\042: 301"
    "2, \042definition\042: \042lock\042, \042extradata\042: \0420\042}, {\042id\042: 3013, \042definitio"
    "n\042: \042outfit\042, \042extradata\042: \0420\042}, {\042id\042: 3014, \042definition\042: \042spa"
    "ce\042, \042extradata\042: \0420\042}, {\042id\042: 3015, \042definition\042: \042present\042, \042e"
    "xtradata\042: \0420\042}, {\042id\042: 3016, \042definition\042: \042jukebox\042, \042extradata\042:"
    " \0420\042}, {\042id\042: 3017, \042definition\042: \042disc\042, \042extradata\042: \0420\042}, {\042"
    "id\042: 3018, \042definition\042: \042fridge\042, \042extradata\042: \0420\042}, {\042id\042: 3019, "
    "\042definition\042: \042tap\042, \042extradata\042: \0420\042}, {\042id\042: 3020, \042definition\042"
    ": \042tv\042, \042extradata\042: \0420\042}, {\042id\042: 3021, \042definition\042: \042gate\042, \042"
    "extradata\042: \0420\042}, {\042id\042: 3022, \042definition\042: \042cannon\042, \042extradata\042:"
    " \0420\042}, {\042id\042: 3023, \042definition\042: \042monster\042, \042extradata\042: \0420\042}, "
    "{\042id\042: 3024, \042definition\042: \042score\042, \042extradata\042: \0420\042}, {\042id\042: 30"
    "25, \042definition\042: \042door\042, \042extradata\042: \0420\042}, {\042id\042: 3026, \042definiti"
    "on\042: \042pad\042, \042extradata\042: \0420\042}, {\042id\042: 3027, \042definition\042: \042lamp\042"
    ", \042extradata\042: \0420\042}, {\042id\042: 3028, \042definition\042: \042remote\042, \042extradat"
    "a\042: \0420\042}, {\042id\042: 3029, \042definition\042: \042terminal\042, \042extradata\042: \0420"
    "\042}, {\042id\042: 3030, \042definition\042: \042puzzle\042, \042extradata\042: \0420\042}, {\042id"
    "\042: 3031, \042definition\042: \042pyramid\042, \042extradata\042: \0420\042}, {\042id\042: 3032, \042"
    "definition\042: \042fxtile\042, \042extradata\042: \0420\042}, {\042id\042: 3033, \042definition\042"
    ": \042trophy\042, \042extradata\042: \0420\042}, {\042id\042: 3034, \042definition\042: \042egg\042,"
    " \042extradata\042: \0420\042}, {\042id\042: 3035, \042definition\042: \042badges\042, \042extradata"
    "\042: \0420\042}, {\042id\042: 3036, \042definition\042: \042nest\042, \042extradata\042: \0420\042}"
    ", {\042id\042: 3037, \042definition\042: \042roller\042, \042extradata\042: \0420\042}, {\042id\042:"
    " 3038, \042definition\042: \042oneway\042, \042extradata\042: \0420\042}, {\042id\042: 3039, \042def"
    "inition\042: \042pool\042, \042extradata\042: \0420\042}, {\042id\042: 3040, \042definition\042: \042"
    "timer\042, \042extradata\042: \0420\042}, {\042id\042: 3041, \042definition\042: \042votes\042, \042"
    "extradata\042: \0420\042}, {\042id\042: 3042, \042definition\042: \042gflag\042, \042extradata\042: "
    "\0420\042}, {\042id\042: 3043, \042definition\042: \042ggate\042, \042extradata\042: \0420\042}, {\042"
    "id\042: 3044, \042definition\042: \042gforum\042, \042extradata\042: \0420\042}, {\042id\042: 3045, "
    "\042definition\042: \042pole\042, \042extradata\042: \0420\042}, {\042id\042: 3046, \042definition\042"
    ": \042bbtile\042, \042extradata\042: \0420\042}, {\042id\042: 3047, \042definition\042: \042fztile\042"
    ", \042extradata\042: \0420\042}, {\042id\042: 3048, \042definition\042: \042goal\042, \042extradata\042"
    ": \0420\042}, {\042id\042: 3049, \042definition\042: \042note\042, \042extradata\042: \0420\042}, {\042"
    "id\042: 3050, \042definition\042: \042dimmer\042, \042extradata\042: \0420\042}, {\042id\042: 3051, "
    "\042definition\042: \042image\042, \042extradata\042: \0420\042}, {\042id\042: 3052, \042definition\042"
    ": \042poster\042, \042extradata\042: \0420\042}, {\042id\042: 3053, \042definition\042: \042wf_trg_s"
    "ays_something\042, \042extradata\042: \0420\042}, {\042id\042: 3054, \042definition\042: \042wf_trg_"
    "walks_on_furni\042, \042extradata\042: \0420\042}, {\042id\042: 3055, \042definition\042: \042wf_trg"
    "_enter_room\042, \042extradata\042: \0420\042}, {\042id\042: 3056, \042definition\042: \042wf_trg_pe"
    "riodically\042, \042extradata\042: \0420\042}, {\042id\042: 3057, \042definition\042: \042wf_trg_sta"
    "te_changed\042, \042extradata\042: \0420\042}, {\042id\042: 3058, \042definition\042: \042wf_cnd_use"
    "r_count_in\042, \042extradata\042: \0420\042}, {\042id\042: 3059, \042definition\042: \042wf_cnd_has"
    "_furni_on\042, \042extradata\042: \0420\042}, {\042id\042: 3060, \042definition\042: \042wf_act_show"
    "_message\042, \042extradata\042: \0420\042}, {\042id\042: 3061, \042definition\042: \042wf_act_toggl"
    "e_state\042, \042extradata\042: \0420\042}, {\042id\042: 3062, \042definition\042: \042wf_act_move_r"
    "otate\042, \042extradata\042: \0420\042}, {\042id\042: 3063, \042definition\042: \042wf_act_teleport"
    "_to\042, \042extradata\042: \0420\042}, {\042id\042: 3064, \042definition\042: \042wf_act_give_effec"
    "t\042, \042extradata\042: \0420\042}, {\042id\042: 3065, \042definition\042: \042wf_act_bot_talk\042"
    ", \042extradata\042: \0420\042}, {\042id\042: 3066, \042definition\042: \042wf_xtra_random\042, \042"
    "extradata\042: \0420\042}, {\042id\042: 3067, \042definition\042: \042altar\042, \042extradata\042: "
    "\0420\042}]}\0122\012{\042look\042: \042hd-180-1.ch-210-66\042, \042motto\042: \042\042, \042gender\042"
    ": \042M\042, \042home_room\042: 0, \042credits\042: 5000, \042pixels\042: 500, \042points\042: 50, \042"
    "respect_received\042: 0, \042respect_given\042: 0, \042respect_to_give\042: 3, \042pet_respect_to_gi"
    "ve\042: 3, \042allow_name_change\042: false, \042rank\042: 1, \042achievement_score\042: 0, \042achi"
    "evements\042: [], \042currencies\042: [[0, 500], [5, 50]], \042username\042: \042Bob\042, \042badges"
    "\042: [{\042id\042: 2, \042code\042: \042ACH_Test1\042, \042slot\042: 0}], \042items\042: [{\042id\042"
    ": 4000, \042definition\042: 100, \042extradata\042: \0420\042}, {\042id\042: 4001, \042definition\042"
    ": 127, \042extradata\042: \0420\042}]}\0123\012{\042look\042: \042hd-180-1.ch-210-66\042, \042motto\042"
    ": \042\042, \042gender\042: \042F\042, \042home_room\042: 0, \042credits\042: 5000, \042pixels\042: "
    "500, \042points\042: 50, \042respect_received\042: 0, \042respect_given\042: 0, \042respect_to_give\042"
    ": 3, \042pet_respect_to_give\042: 3, \042allow_name_change\042: false, \042rank\042: 7, \042achievem"
    "ent_score\042: 0, \042achievements\042: [], \042currencies\042: [[0, 500], [5, 50]], \042username\042"
    ": \042Carol\042, \042badges\042: [{\042id\042: 3, \042code\042: \042ADM\042, \042slot\042: 1}], \042"
    "items\042: []}\0001\012{\042owner_id\042: 1, \042owner_name\042: \042Alice\042, \042name\042: \042Wo"
    "rld\042, \042description\042: \042all of it\042, \042model\042: \042model_world\042, \042state\042: "
    "0, \042password\042: \042\042, \042users_max\042: 25, \042category\042: 1, \042trade_mode\042: 2, \042"
    "score\042: 0, \042tags\042: [\042fuzz\042], \042paper_floor\042: \0420.0\042, \042paper_wall\042: \042"
    "0.0\042, \042paper_landscape\042: \0420.0\042, \042moodlight\042: \042\042, \042wall_thickness\042: "
    "0, \042floor_thickness\042: 0, \042wall_height\042: -1, \042hide_wall\042: false, \042allow_pets\042"
    ": true, \042allow_pets_eat\042: true, \042allow_walkthrough\042: true, \042staff_pick\042: false, \042"
    "word_filter\042: [\042bad\042], \042mute_option\042: 1, \042kick_option\042: 1, \042ban_option\042: "
    "1, \042chat_mode\042: 0, \042chat_weight\042: 1, \042chat_speed\042: 1, \042chat_distance\042: 50, \042"
    "chat_protection\042: 2, \042rights\042: [], \042bans\042: [], \042items\042: [{\042id\042: 1000, \042"
    "owner\042: 1, \042definition\042: 100, \042x\042: 0, \042y\042: 0, \042z\042: 0, \042rotation\042: 2"
    ", \042extradata\042: \0420\042}, {\042id\042: 1001, \042owner\042: 1, \042definition\042: 101, \042x"
    "\042: 1, \042y\042: 0, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042"
    ": 1002, \042owner\042: 1, \042definition\042: 102, \042x\042: 2, \042y\042: 0, \042z\042: 0, \042rot"
    "ation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1003, \042owner\042: 1, \042definition\042"
    ": 103, \042x\042: 3, \042y\042: 0, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042},"
    " {\042id\042: 1004, \042owner\042: 1, \042definition\042: 104, \042x\042: 4, \042y\042: 0, \042z\042"
    ": 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1005, \042owner\042: 1, \042de"
    "finition\042: 105, \042x\042: 5, \042y\042: 0, \042z\042: 0, \042rotation\042: 2, \042extradata\042:"
    " \0420\042}, {\042id\042: 1006, \042owner\042: 1, \042definition\042: 106, \042x\042: 6, \042y\042: "
    "0, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1007, \042owner\042"
    ": 1, \042definition\042: 107, \042x\042: 7, \042y\042: 0, \042z\042: 0, \042rotation\042: 2, \042ext"
    "radata\042: \0420\042}, {\042id\042: 1008, \042owner\042: 1, \042definition\042: 108, \042x\042: 8, "
    "\042y\042: 0, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1009, \042"
    "owner\042: 1, \042definition\042: 109, \042x\042: 9, \042y\042: 0, \042z\042: 0, \042rotation\042: 2"
    ", \042extradata\042: \042M;hd-180-1;Dummy\042}, {\042id\042: 1010, \042owner\042: 1, \042definition\042"
    ": 110, \042x\042: 10, \042y\042: 0, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}"
    ", {\042id\042: 1011, \042owner\042: 1, \042definition\042: 111, \042x\042: 11, \042y\042: 0, \042z\042"
    ": 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1012, \042owner\042: 1, \042de"
    "finition\042: 112, \042x\042: 0, \042y\042: 1, \042z\042: 0, \042rotation\042: 2, \042extradata\042:"
    " \0420\042}, {\042id\042: 1014, \042owner\042: 1, \042definition\042: 114, \042x\042: 2, \042y\042: "
    "1, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1016, \042owner\042"
    ": 1, \042definition\042: 116, \042x\042: 4, \042y\042: 1, \042z\042: 0, \042rotation\042: 2, \042ext"
    "radata\042: \0420\042}, {\042id\042: 1018, \042owner\042: 1, \042definition\042: 118, \042x\042: 6, "
    "\042y\042: 1, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1019, \042"
    "owner\042: 1, \042definition\042: 119, \042x\042: 7, \042y\042: 1, \042z\042: 0, \042rotation\042: 2"
    ", \042extradata\042: \0420\042}, {\042id\042: 1020, \042owner\042: 1, \042definition\042: 120, \042x"
    "\042: 8, \042y\042: 1, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042"
    ": 1021, \042owner\042: 1, \042definition\042: 121, \042x\042: 9, \042y\042: 1, \042z\042: 0, \042rot"
    "ation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1022, \042owner\042: 1, \042definition\042"
    ": 122, \042x\042: 10, \042y\042: 1, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}"
    ", {\042id\042: 1023, \042owner\042: 1, \042definition\042: 123, \042x\042: 11, \042y\042: 1, \042z\042"
    ": 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1024, \042owner\042: 1, \042de"
    "finition\042: 124, \042x\042: 0, \042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042extradata\042:"
    " \0420\042}, {\042id\042: 1025, \042owner\042: 1, \042definition\042: 125, \042x\042: 1, \042y\042: "
    "2, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1026, \042owner\042"
    ": 1, \042definition\042: 126, \042x\042: 2, \042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042ext"
    "radata\042: \0420\042}, {\042id\042: 1027, \042owner\042: 1, \042definition\042: 127, \042x\042: 3, "
    "\042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0421\042}, {\042id\042: 1028, \042"
    "owner\042: 1, \042definition\042: 128, \042x\042: 4, \042y\042: 2, \042z\042: 0, \042rotation\042: 2"
    ", \042extradata\042: \0420\042}, {\042id\042: 1029, \042owner\042: 1, \042definition\042: 129, \042x"
    "\042: 5, \042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042"
    ": 1030, \042owner\042: 1, \042definition\042: 130, \042x\042: 6, \042y\042: 2, \042z\042: 0, \042rot"
    "ation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1031, \042owner\042: 1, \042definition\042"
    ": 131, \042x\042: 7, \042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042},"
    " {\042id\042: 1032, \042owner\042: 1, \042definition\042: 132, \042x\042: 8, \042y\042: 2, \042z\042"
    ": 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1033, \042owner\042: 1, \042de"
    "finition\042: 133, \042x\042: 9, \042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042extradata\042:"
    " \042Alice\134t1-1-2026\134tgg\042}, {\042id\042: 1034, \042owner\042: 1, \042definition\042: 134, \042"
    "x\042: 10, \042y\042: 2, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042"
    ": 1035, \042owner\042: 1, \042definition\042: 135, \042x\042: 11, \042y\042: 2, \042z\042: 0, \042ro"
    "tation\042: 2, \042extradata\042: \042ACH_Test1\134tAlice\134t1-1-2026\042}, {\042id\042: 1036, \042"
    "owner\042: 1, \042definition\042: 136, \042x\042: 0, \042y\042: 3, \042z\042: 0, \042rotation\042: 2"
    ", \042extradata\042: \0420\042}, {\042id\042: 1037, \042owner\042: 1, \042definition\042: 137, \042x"
    "\042: 1, \042y\042: 3, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042"
    ": 1038, \042owner\042: 1, \042definition\042: 138, \042x\042: 2, \042y\042: 3, \042z\042: 0, \042rot"
    "ation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1039, \042owner\042: 1, \042definition\042"
    ": 139, \042x\042: 5, \042y\042: 3, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042},"
    " {\042id\042: 1040, \042owner\042: 1, \042definition\042: 140, \042x\042: 6, \042y\042: 3, \042z\042"
    ": 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1041, \042owner\042: 1, \042de"
    "finition\042: 141, \042x\042: 7, \042y\042: 3, \042z\042: 0, \042rotation\042: 2, \042extradata\042:"
    " \0420\042}, {\042id\042: 1042, \042owner\042: 1, \042definition\042: 142, \042x\042: 8, \042y\042: "
    "3, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1043, \042owner\042"
    ": 1, \042definition\042: 143, \042x\042: 9, \042y\042: 3, \042z\042: 0, \042rotation\042: 2, \042ext"
    "radata\042: \0420\042}, {\042id\042: 1044, \042owner\042: 1, \042definition\042: 144, \042x\042: 10,"
    " \042y\042: 3, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1045, "
    "\042owner\042: 1, \042definition\042: 145, \042x\042: 11, \042y\042: 3, \042z\042: 0, \042rotation\042"
    ": 2, \042extradata\042: \0420\042}, {\042id\042: 1046, \042owner\042: 1, \042definition\042: 146, \042"
    "x\042: 0, \042y\042: 4, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042"
    ": 1047, \042owner\042: 1, \042definition\042: 147, \042x\042: 1, \042y\042: 4, \042z\042: 0, \042rot"
    "ation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1048, \042owner\042: 1, \042definition\042"
    ": 148, \042x\042: 2, \042y\042: 4, \042z\042: 0, \042rotation\042: 2, \042extradata\042: \0420\042},"
    " {\042id\042: 1053, \042owner\042: 1, \042definition\042: 167, \042x\042: 7, \042y\042: 4, \042z\042"
    ": 0, \042rotation\042: 2, \042extradata\042: \0420\042}, {\042id\042: 1500, \042owner\042: 1, \042de"
    "finition\042: 153, \042x\042: 9, \042y\042: 1, \042z\042: 0.0, \042rotation\042: 0, \042extradata\042"
    ": \0420\042}, {\042id\042: 1501, \042owner\042: 1, \042definition\042: 154, \042x\042: 9, \042y\042:"
    " 1, \042z\042: 1.0, \042rotation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1502, \042owner"
    "\042: 1, \042definition\042: 155, \042x\042: 9, \042y\042: 1, \042z\042: 2.0, \042rotation\042: 0, \042"
    "extradata\042: \0420\042}, {\042id\042: 1503, \042owner\042: 1, \042definition\042: 156, \042x\042: "
    "9, \042y\042: 1, \042z\042: 3.0, \042rotation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 15"
    "04, \042owner\042: 1, \042definition\042: 157, \042x\042: 9, \042y\042: 1, \042z\042: 4.0, \042rotat"
    "ion\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1505, \042owner\042: 1, \042definition\042: "
    "158, \042x\042: 9, \042y\042: 1, \042z\042: 5.0, \042rotation\042: 0, \042extradata\042: \0420\042},"
    " {\042id\042: 1506, \042owner\042: 1, \042definition\042: 159, \042x\042: 9, \042y\042: 1, \042z\042"
    ": 6.0, \042rotation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1507, \042owner\042: 1, \042"
    "definition\042: 160, \042x\042: 9, \042y\042: 1, \042z\042: 7.0, \042rotation\042: 0, \042extradata\042"
    ": \0420\042}, {\042id\042: 1508, \042owner\042: 1, \042definition\042: 161, \042x\042: 9, \042y\042:"
    " 1, \042z\042: 8.0, \042rotation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1509, \042owner"
    "\042: 1, \042definition\042: 162, \042x\042: 9, \042y\042: 1, \042z\042: 9.0, \042rotation\042: 0, \042"
    "extradata\042: \0420\042}, {\042id\042: 1510, \042owner\042: 1, \042definition\042: 163, \042x\042: "
    "9, \042y\042: 1, \042z\042: 10.0, \042rotation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1"
    "511, \042owner\042: 1, \042definition\042: 164, \042x\042: 9, \042y\042: 1, \042z\042: 11.0, \042rot"
    "ation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1512, \042owner\042: 1, \042definition\042"
    ": 165, \042x\042: 9, \042y\042: 1, \042z\042: 12.0, \042rotation\042: 0, \042extradata\042: \0420\042"
    "}, {\042id\042: 1513, \042owner\042: 1, \042definition\042: 166, \042x\042: 9, \042y\042: 1, \042z\042"
    ": 13.0, \042rotation\042: 0, \042extradata\042: \0420\042}, {\042id\042: 1049, \042owner\042: 1, \042"
    "definition\042: 149, \042wall\042: \042:w=0,3 l=10,30 r\042, \042extradata\042: \042FFFF33 hello\042"
    "}, {\042id\042: 1050, \042owner\042: 1, \042definition\042: 150, \042wall\042: \042:w=0,4 l=10,30 r\042"
    ", \042extradata\042: \0422,1,2,#000000,255\042}, {\042id\042: 1051, \042owner\042: 1, \042definition"
    "\042: 151, \042wall\042: \042:w=0,5 l=10,30 r\042, \042extradata\042: \0420\042}, {\042id\042: 1052,"
    " \042owner\042: 1, \042definition\042: 152, \042wall\042: \042:w=0,6 l=10,30 r\042, \042extradata\042"
    ": \0420\042}], \042wired\042: [{\042id\042: 1500, \042ints\042: [0], \042text\042: \042hello\042, \042"
    "items\042: []}, {\042id\042: 1501, \042ints\042: [], \042text\042: \042\042, \042items\042: [1002]},"
    " {\042id\042: 1502, \042ints\042: [], \042text\042: \042\042, \042items\042: []}, {\042id\042: 1503,"
    " \042ints\042: [2], \042text\042: \042\042, \042items\042: []}, {\042id\042: 1504, \042ints\042: [],"
    " \042text\042: \042\042, \042items\042: [1027]}, {\042id\042: 1505, \042ints\042: [1, 10], \042text\042"
    ": \042\042, \042items\042: []}, {\042id\042: 1506, \042ints\042: [0], \042text\042: \042\042, \042it"
    "ems\042: [1000]}, {\042id\042: 1507, \042ints\042: [], \042text\042: \042wired says hi\042, \042item"
    "s\042: []}, {\042id\042: 1508, \042ints\042: [], \042text\042: \042\042, \042items\042: [1027, 1004]"
    "}, {\042id\042: 1509, \042ints\042: [1, 1], \042text\042: \042\042, \042items\042: [1003]}, {\042id\042"
    ": 1510, \042ints\042: [], \042text\042: \042\042, \042items\042: [1026]}, {\042id\042: 1511, \042int"
    "s\042: [4], \042text\042: \042\042, \042items\042: []}, {\042id\042: 1512, \042ints\042: [0], \042te"
    "xt\042: \042Frank\134thello\042, \042items\042: []}, {\042id\042: 1513, \042ints\042: [], \042text\042"
    ": \042\042, \042items\042: []}]}\0001\012{\042owner\042: 1, \042room\042: 1, \042name\042: \042Fuzze"
    "rs\042, \042description\042: \042a group\042, \042badge\042: \042b0503Xs09114\042, \042state\042: 0,"
    " \042rights\042: true, \042colour_one\042: 3, \042colour_two\042: 4, \042created\042: 1767225600, \042"
    "forum\042: true, \042read_forum\042: 0, \042post_messages\042: 0, \042post_threads\042: 1, \042mod_f"
    "orum\042: 2, \042members\042: [{\042user\042: 1, \042rank\042: 0, \042since\042: 1767225600}, {\042u"
    "ser\042: 3, \042rank\042: 2, \042since\042: 1767225605}]}\0001\012{\042state\042: 1, \042type\042: 1"
    ", \042category\042: 4, \042created\042: 1767225600, \042sender\042: 2, \042sender_name\042: \042Bob\042"
    ", \042reported\042: 1, \042reported_name\042: \042Alice\042, \042room\042: 1, \042group\042: 0, \042"
    "thread\042: 0, \042post\042: 0, \042mod\042: 0, \042mod_name\042: \042\042, \042message\042: \042hel"
    "p\042, \042chat\042: [{\042user\042: 1, \042username\042: \042Alice\042, \042message\042: \042hi\042"
    "}]}\0001\012{\042group\042: 1, \042opener\042: 1, \042subject\042: \042First\042, \042created\042: 1"
    "767225600, \042updated\042: 1767225609, \042state\042: 0, \042pinned\042: true, \042locked\042: fals"
    "e, \042admin\042: 0}\0001\012{\042thread\042: 1, \042index\042: 0, \042user\042: 1, \042message\042:"
    " \042hello\042, \042created\042: 1767225600, \042state\042: 0, \042admin\042: 0}\0122\012{\042thread"
    "\042: 1, \042index\042: 1, \042user\042: 3, \042message\042: \042hi back\042, \042created\042: 17672"
    "25609, \042state\042: 20, \042admin\042: 3, \042admin_at\042: 1767225620}\0001\012{\042views\042: [["
    "1, 1767225610], [3, 1767225611]]}\0001\012{\042owner\042: 1, \042room\042: 1, \042name\042: \042Rex\042"
    ", \042type\042: 0, \042race\042: 3, \042color\042: \042FFFFFF\042, \042experience\042: 40, \042energ"
    "y\042: 90, \042happiness\042: 80, \042respect\042: 2, \042hunger\042: 10, \042thirst\042: 10, \042cr"
    "eated\042: 1767225600, \042x\042: 5, \042y\042: 6, \042z\042: 0, \042rotation\042: 2}\0122\012{\042o"
    "wner\042: 1, \042room\042: 1, \042name\042: \042Bolt\042, \042type\042: 15, \042race\042: 3, \042col"
    "or\042: \042FFFFFF\042, \042experience\042: 40, \042energy\042: 90, \042happiness\042: 80, \042respe"
    "ct\042: 2, \042hunger\042: 10, \042thirst\042: 10, \042created\042: 1767225600, \042x\042: 6, \042y\042"
    ": 6, \042z\042: 0, \042rotation\042: 2, \042hair_style\042: 2, \042hair_color\042: 5, \042saddle\042"
    ": true, \042anyone_can_ride\042: true, \042saddle_definition\042: 102}\0123\012{\042owner\042: 1, \042"
    "room\042: 1, \042name\042: \042Fern\042, \042type\042: 16, \042race\042: 3, \042color\042: \042FFFFF"
    "F\042, \042experience\042: 40, \042energy\042: 90, \042happiness\042: 80, \042respect\042: 2, \042hu"
    "nger\042: 10, \042thirst\042: 10, \042created\042: 1767225600, \042x\042: 7, \042y\042: 6, \042z\042"
    ": 0, \042rotation\042: 2, \042body\042: 1, \042hue\042: 2, \042nose\042: 3, \042nose_color\042: 4, \042"
    "eyes\042: 5, \042eyes_color\042: 6, \042mouth\042: 7, \042mouth_color\042: 8, \042death\042: 1767312"
    "000, \042can_breed\042: true, \042publicly_breedable\042: true, \042died\042: false}\0124\012{\042ow"
    "ner\042: 1, \042room\042: 0, \042name\042: \042Gnorm\042, \042type\042: 26, \042race\042: 3, \042col"
    "or\042: \042FFFFFF\042, \042experience\042: 40, \042energy\042: 90, \042happiness\042: 80, \042respe"
    "ct\042: 2, \042hunger\042: 10, \042thirst\042: 10, \042created\042: 1767225600, \042x\042: 5, \042y\042"
    ": 6, \042z\042: 0, \042rotation\042: 2, \042gnome\042: \042hd-1\042}\0125\012{\042owner\042: 1, \042"
    "room\042: 0, \042name\042: \042Pup\042, \042type\042: 0, \042race\042: 3, \042color\042: \042FFFFFF\042"
    ", \042experience\042: 40, \042energy\042: 90, \042happiness\042: 80, \042respect\042: 2, \042hunger\042"
    ": 10, \042thirst\042: 10, \042created\042: 1767225600, \042x\042: 5, \042y\042: 6, \042z\042: 0, \042"
    "rotation\042: 2}\0001\012{\042owner\042: 1, \042room\042: 1, \042name\042: \042Frank\042, \042motto\042"
    ": \042beep\042, \042figure\042: \042hd-180-1\042, \042gender\042: \042M\042, \042x\042: 5, \042y\042"
    ": 8, \042z\042: 0, \042rotation\042: 4, \042chat_auto\042: true, \042chat_random\042: false, \042cha"
    "t_delay\042: 10, \042dance\042: 0, \042walks\042: true, \042type\042: \042bartender\042, \042effect\042"
    ": 0, \042bubble\042: 0}\0122\012{\042owner\042: 1, \042room\042: 0, \042name\042: \042Robo\042, \042"
    "motto\042: \042beep\042, \042figure\042: \042hd-180-1\042, \042gender\042: \042M\042, \042x\042: 5, "
    "\042y\042: 8, \042z\042: 0, \042rotation\042: 4, \042chat_auto\042: false, \042chat_random\042: fals"
    "e, \042chat_delay\042: 10, \042dance\042: 0, \042walks\042: true, \042type\042: \042generic\042, \042"
    "effect\042: 0, \042bubble\042: 0}\0001\012{\042seller\042: 2, \042price\042: 10, \042state\042: 1, \042"
    "listed\042: 1767225600, \042sold\042: 0, \042item\042: 4002, \042definition\042: 100, \042extradata\042"
    ": \042\042, \042limited_number\042: 0, \042limited_stack\042: 0}",
    17362};

// The furniture definitions the world's items have (id, item_name, changes to fake_redis.hpp's furni_row).
inline const Furni FURNITURE[] = {
    {100, "chair", {{"interaction_type", "default"}, {"allow_sit", "1"}, {"stack_height", "0.50"}}},
    {101, "bed", {{"interaction_type", "default"}, {"allow_lay", "1"}, {"width", "1"}, {"length", "2"}}},
    {102, "rug", {{"interaction_type", "default"}, {"allow_walk", "1"}, {"stack_height", "0.00"}}},
    {103, "dice", {{"interaction_type", "dice"}, {"interaction_modes_count", "7"}}},
    {104, "wheel", {{"interaction_type", "colorwheel"}, {"interaction_modes_count", "10"}}},
    {105, "helper", {{"interaction_type", "stack_helper"}}},
    {106, "magic", {{"interaction_type", "tile_walkmagic"}, {"allow_walk", "1"}}},
    {107, "lift", {{"interaction_type", "multiheight"}, {"multiheight", "1.0;0.5;0.0"}}},
    {108, "toner", {{"interaction_type", "background_toner"}}},
    {109, "dummy", {{"interaction_type", "mannequin"}}},
    {110, "fgate", {{"interaction_type", "football_gate"}}},
    {111, "adsbg", {{"interaction_type", "ads_bg"}}},
    {112, "lock", {{"interaction_type", "love_lock"}}},
    {113, "outfit", {{"interaction_type", "clothing"}, {"customparams", "1"}}},
    {114, "space", {{"interaction_type", "rentable_space"}, {"width", "2"}, {"length", "2"}}},
    {115, "present", {{"interaction_type", "gift"}}},
    {116, "jukebox", {{"interaction_type", "jukebox"}}},
    {117, "disc", {{"interaction_type", "musicdisc"}, {"type", "s"}}},
    {118, "fridge", {{"interaction_type", "vendingmachine"}, {"vending_ids", "4,19"}}},
    {119, "tap", {{"interaction_type", "vendingmachine_no_sides"}, {"vending_ids", "2"}}},
    {120, "tv", {{"interaction_type", "youtube"}}},
    {121, "gate", {{"interaction_type", "gate"}}},
    {122, "cannon", {{"interaction_type", "cannon"}}},
    {123, "monster", {{"interaction_type", "crackable_monster"}}},
    {124, "score", {{"interaction_type", "wf_highscore"}}},
    {125, "door", {{"interaction_type", "teleport"}}},
    {126, "pad", {{"interaction_type", "teleporttile"}, {"allow_walk", "1"}}},
    {127, "lamp", {{"interaction_type", "switch"}, {"interaction_modes_count", "3"}}},
    {128, "remote", {{"interaction_type", "switch_remote_control"}, {"interaction_modes_count", "2"}}},
    {129, "terminal", {{"interaction_type", "information_terminal"}}},
    {130, "puzzle", {{"interaction_type", "puzzle_box"}}},
    {131, "pyramid", {{"interaction_type", "pyramid"}}},
    {132, "fxtile", {{"interaction_type", "effect_tile"}, {"allow_walk", "1"}, {"effect_id_male", "4"}, {"effect_id_female", "5"}}},
    {133, "trophy", {{"interaction_type", "trophy"}}},
    {134, "egg", {{"interaction_type", "crackable"}}},
    {135, "badges", {{"interaction_type", "badge_display"}}},
    {136, "nest", {{"interaction_type", "breeding_nest"}}},
    {137, "roller", {{"interaction_type", "roller"}, {"allow_walk", "1"}, {"stack_height", "0.50"}}},
    {138, "oneway", {{"interaction_type", "onewaygate"}}},
    {139, "pool", {{"interaction_type", "water_item"}, {"allow_walk", "1"}}},
    {140, "timer", {{"interaction_type", "game_timer"}}},
    {141, "votes", {{"interaction_type", "vote_counter"}}},
    {142, "gflag", {{"interaction_type", "guild_furni"}}},
    {143, "ggate", {{"interaction_type", "guild_gate"}}},
    {144, "gforum", {{"interaction_type", "guild_forum"}}},
    {145, "pole", {{"interaction_type", "sticky_pole"}}},
    {146, "bbtile", {{"interaction_type", "battlebanzai_tile"}, {"allow_walk", "1"}}},
    {147, "fztile", {{"interaction_type", "freeze_tile"}, {"allow_walk", "1"}}},
    {148, "goal", {{"interaction_type", "football_goal_red"}}},
    {149, "note", {{"interaction_type", "postit"}, {"type", "i"}}},
    {150, "dimmer", {{"interaction_type", "dimmer"}, {"type", "i"}}},
    {151, "image", {{"interaction_type", "external_image"}, {"type", "i"}}},
    {152, "poster", {{"interaction_type", "default"}, {"type", "i"}}},
    {153, "wf_trg_says_something", {{"interaction_type", "wf_trg_says_something"}}},
    {154, "wf_trg_walks_on_furni", {{"interaction_type", "wf_trg_walks_on_furni"}}},
    {155, "wf_trg_enter_room", {{"interaction_type", "wf_trg_enter_room"}}},
    {156, "wf_trg_periodically", {{"interaction_type", "wf_trg_periodically"}}},
    {157, "wf_trg_state_changed", {{"interaction_type", "wf_trg_state_changed"}}},
    {158, "wf_cnd_user_count_in", {{"interaction_type", "wf_cnd_user_count_in"}}},
    {159, "wf_cnd_has_furni_on", {{"interaction_type", "wf_cnd_has_furni_on"}}},
    {160, "wf_act_show_message", {{"interaction_type", "wf_act_show_message"}}},
    {161, "wf_act_toggle_state", {{"interaction_type", "wf_act_toggle_state"}}},
    {162, "wf_act_move_rotate", {{"interaction_type", "wf_act_move_rotate"}}},
    {163, "wf_act_teleport_to", {{"interaction_type", "wf_act_teleport_to"}}},
    {164, "wf_act_give_effect", {{"interaction_type", "wf_act_give_effect"}}},
    {165, "wf_act_bot_talk", {{"interaction_type", "wf_act_bot_talk"}}},
    {166, "wf_xtra_random", {{"interaction_type", "wf_xtra_random"}}},
    {167, "altar", {{"interaction_type", "default"}}},
};

// The catalog data its modules read (kind, key, field, value).
inline const Entry REDIS[] = {
    {"hash", "room_models", "model_world", "0|5|2|0|000000000000\015\012000000000000\015\012000000000000\015\012000xx0000000\015\012000000000000"
    "\015\012000000000000\015\012000000000000\015\012000000000000\015\012000000001111\015\012000000001111"
    "\015\012000000001111\015\012000000001111"},
    {"list", "crafting:altar:167", "", "1\011lamp_recipe\011127\011lamp\0110\0110\011\011100:chair:2,102:rug:1"},
    {"hash", "crafting:recipes", "lamp_recipe", "1\011lamp_recipe\011127\011lamp\0110\0110\011\011100:chair:2,102:rug:1"},
    {"hash", "pet_type:0", "name", "dog"},
    {"hash", "pet_type:0", "offspring", "-1"},
    {"hash", "pet_type:0", "happy", "sml;dan"},
    {"hash", "pet_type:0", "tired", "lay"},
    {"hash", "pet_type:0", "random", "snf"},
    {"hash", "pet_type:0", "swim", "1"},
    {"hash", "pet_type:0", "commands", "0:1,1:1,2:2,3:2,6:3,7:3,13:4"},
    {"hash", "pet_type:0", "races", "0:1:2:1:1;3:4:5:1:0"},
    {"hash", "pet_type:0", "breeding", "1:3;2:4"},
    {"hash", "pet_type:0", "vocal:GENERIC_HAPPY", "Woof!"},
    {"hash", "pet_type:15", "name", "horse"},
    {"hash", "pet_type:15", "races", "0:1:2:1:1"},
    {"hash", "pet_type:15", "commands", "0:1,1:1,2:2"},
    {"hash", "pet_type:16", "name", "monsterplant"},
    {"hash", "pet_type:16", "races", "0:1:2:0:0"},
    {"hash", "pet_commands", "0", "free|1|5|0|0"},
    {"hash", "pet_commands", "1", "sit|1|5|1|1"},
    {"hash", "pet_commands", "2", "down|2|10|1|1"},
    {"hash", "pet_commands", "3", "here|2|10|1|1"},
    {"hash", "soundtrack:1", "code", "track_one"},
    {"hash", "soundtrack:1", "name", "One"},
    {"hash", "soundtrack:1", "author", "Fuzz"},
    {"hash", "soundtrack:1", "track", "1:1:4"},
    {"hash", "soundtrack:1", "length", "30"},
    {"hash", "soundtrack:by_code", "track_one", "1"},
    {"hash", "group_parts:base", "1", "base_basic_1.gif|"},
    {"hash", "group_parts:symbol", "1", "symbol_star.gif|"},
    {"hash", "group_parts:base_color", "1", "ffd601|"},
    {"hash", "group_parts:symbol_color", "1", "ffd601|"},
    {"hash", "group_parts:background_color", "1", "ffd601|"},
    {"list", "talents:citizenship", "", "1\0111:RoomEntry:1,2:FriendListSize:1\011\011\011ACH_Citizen"},
    {"list", "talents:helper", "", "1\0111:RoomEntry:2\011100\011USE_GUIDE_TOOL\011"},
    {"list", "hotel_view:news", "", "1\037News\037text\037Go\0371\037navigator/goto/1\037news.png"},
    {"list", "catalog:recycler", "", "1\011127\011lamp\011s\01110"},
    {"hash", "settings", "recycler.value", "2"},
    {"hash", "settings", "hotel.ecotron.rarity.chance.1", "1"},
    {"hash", "settings", "hotel.marketplace.enabled", "1"},
    {"hash", "settings", "hotel.trading.enabled", "1"},
    {"hash", "texts", "camera.disabled", "no camera"},
    {"hash", "texts", "floorplan.permission", "no"},
    {"hash", "furni:by_name", "chair", "100"},
    {"hash", "furni:by_name", "lamp", "127"},
};
