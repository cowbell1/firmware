#ifdef MESHTASTIC_INCLUDE_INKHUD

// Readable names for meshtastic_HardwareModel values (generated from mesh.pb.h)

#pragma once

#include <cstdint>

namespace NicheGraphics::InkHUD
{

inline const char *hardwareModelName(uint32_t model)
{
    switch (model) {
    case 1:
        return "TLORA V2";
    case 2:
        return "TLORA V1";
    case 3:
        return "TLORA V2 1 1P6";
    case 4:
        return "TBEAM";
    case 5:
        return "HELTEC V2 0";
    case 6:
        return "TBEAM V0P7";
    case 7:
        return "T ECHO";
    case 8:
        return "TLORA V1 1P3";
    case 9:
        return "RAK4631";
    case 10:
        return "HELTEC V2 1";
    case 11:
        return "HELTEC V1";
    case 12:
        return "LILYGO TBEAM S3 CORE";
    case 13:
        return "RAK11200";
    case 14:
        return "NANO G1";
    case 15:
        return "TLORA V2 1 1P8";
    case 16:
        return "TLORA T3 S3";
    case 17:
        return "NANO G1 EXPLORER";
    case 18:
        return "NANO G2 ULTRA";
    case 19:
        return "LORA TYPE";
    case 20:
        return "WIPHONE";
    case 21:
        return "WIO WM1110";
    case 22:
        return "RAK2560";
    case 23:
        return "HELTEC HRU 3601";
    case 24:
        return "HELTEC WIRELESS BRIDGE";
    case 25:
        return "STATION G1";
    case 26:
        return "RAK11310";
    case 27:
        return "MAKERFABS TRACKER";
    case 28:
        return "MAKERFABS RESERVED";
    case 29:
        return "CANARYONE";
    case 30:
        return "RP2040 LORA";
    case 31:
        return "STATION G2";
    case 32:
        return "LORA RELAY V1";
    case 33:
        return "T ECHO PLUS";
    case 34:
        return "PPR";
    case 35:
        return "GENIEBLOCKS";
    case 36:
        return "NRF52 UNKNOWN";
    case 37:
        return "PORTDUINO";
    case 38:
        return "ANDROID SIM";
    case 39:
        return "DIY V1";
    case 40:
        return "NRF52840 PCA10059";
    case 41:
        return "DR DEV";
    case 42:
        return "M5STACK";
    case 43:
        return "HELTEC V3";
    case 44:
        return "HELTEC WSL V3";
    case 45:
        return "BETAFPV 2400 TX";
    case 46:
        return "BETAFPV 900 NANO TX";
    case 47:
        return "RPI PICO";
    case 48:
        return "HELTEC WIRELESS TRACKER";
    case 49:
        return "HELTEC WIRELESS PAPER";
    case 50:
        return "T DECK";
    case 51:
        return "T WATCH S3";
    case 52:
        return "PICOMPUTER S3";
    case 53:
        return "HELTEC HT62";
    case 54:
        return "EBYTE ESP32 S3";
    case 55:
        return "ESP32 S3 PICO";
    case 56:
        return "CHATTER 2";
    case 57:
        return "HELTEC WIRELESS PAPER V1 0";
    case 58:
        return "HELTEC WIRELESS TRACKER V1 0";
    case 59:
        return "UNPHONE";
    case 60:
        return "TD LORAC";
    case 61:
        return "CDEBYTE EORA S3";
    case 62:
        return "TWC MESH V4";
    case 63:
        return "NRF52 PROMICRO DIY";
    case 64:
        return "RADIOMASTER 900 BANDIT NANO";
    case 65:
        return "HELTEC CAPSULE SENSOR V3";
    case 66:
        return "HELTEC VISION MASTER T190";
    case 67:
        return "HELTEC VISION MASTER E213";
    case 68:
        return "HELTEC VISION MASTER E290";
    case 69:
        return "HELTEC MESH NODE T114";
    case 70:
        return "SENSECAP INDICATOR";
    case 71:
        return "TRACKER T1000 E";
    case 72:
        return "RAK3172";
    case 73:
        return "WIO E5";
    case 74:
        return "RADIOMASTER 900 BANDIT";
    case 75:
        return "ME25LS01 4Y10TD";
    case 76:
        return "RP2040 FEATHER RFM95";
    case 77:
        return "M5STACK COREBASIC";
    case 78:
        return "M5STACK CORE2";
    case 79:
        return "RPI PICO2";
    case 80:
        return "M5STACK CORES3";
    case 81:
        return "SEEED XIAO S3";
    case 82:
        return "MS24SF1";
    case 83:
        return "TLORA C6";
    case 84:
        return "WISMESH TAP";
    case 85:
        return "ROUTASTIC";
    case 86:
        return "MESH TAB";
    case 87:
        return "MESHLINK";
    case 88:
        return "XIAO NRF52 KIT";
    case 89:
        return "THINKNODE M1";
    case 90:
        return "THINKNODE M2";
    case 91:
        return "T ETH ELITE";
    case 92:
        return "HELTEC SENSOR HUB";
    case 93:
        return "MUZI BASE";
    case 94:
        return "HELTEC MESH POCKET";
    case 95:
        return "SEEED SOLAR NODE";
    case 96:
        return "NOMADSTAR METEOR PRO";
    case 97:
        return "CROWPANEL";
    case 98:
        return "LINK 32";
    case 99:
        return "SEEED WIO TRACKER L1";
    case 100:
        return "SEEED WIO TRACKER L1 EINK";
    case 101:
        return "MUZI R1 NEO";
    case 102:
        return "T DECK PRO";
    case 103:
        return "T LORA PAGER";
    case 104:
        return "M5STACK RESERVED";
    case 105:
        return "WISMESH TAG";
    case 106:
        return "RAK3312";
    case 107:
        return "THINKNODE M5";
    case 108:
        return "HELTEC MESH SOLAR";
    case 109:
        return "T ECHO LITE";
    case 110:
        return "HELTEC V4";
    case 111:
        return "M5STACK C6L";
    case 112:
        return "M5STACK CARDPUTER ADV";
    case 113:
        return "HELTEC WIRELESS TRACKER V2";
    case 114:
        return "T WATCH ULTRA";
    case 115:
        return "THINKNODE M3";
    case 116:
        return "WISMESH TAP V2";
    case 117:
        return "RAK3401";
    case 118:
        return "RAK6421";
    case 119:
        return "THINKNODE M4";
    case 120:
        return "THINKNODE M6";
    case 121:
        return "MESHSTICK 1262";
    case 122:
        return "TBEAM 1 WATT";
    case 123:
        return "T5 S3 EPAPER PRO";
    case 124:
        return "TBEAM BPF";
    case 125:
        return "MINI EPAPER S3";
    case 126:
        return "TDISPLAY S3 PRO";
    case 127:
        return "HELTEC MESH NODE T096";
    case 128:
        return "MESH TRACKER X1";
    case 129:
        return "THINKNODE M7";
    case 130:
        return "THINKNODE M8";
    case 131:
        return "THINKNODE M9";
    case 132:
        return "HELTEC V4 R8";
    case 133:
        return "HELTEC MESH NODE T1";
    case 134:
        return "STATION G3";
    case 135:
        return "T IMPULSE PLUS";
    case 136:
        return "T ECHO CARD";
    case 137:
        return "SEEED WIO TRACKER L2";
    case 138:
        return "CROWPANEL P4";
    case 139:
        return "HELTEC MESH TOWER V2";
    case 140:
        return "MESHNOLOGY W10";
    case 141:
        return "HELTEC RC32";
    case 142:
        return "HELTEC RC52";
    case 143:
        return "HELTEC RCC6";
    case 144:
        return "SEEED WIO TRACKER L1 PRO 1W";
    case 145:
        return "MESHNOLOGY W12";
    case 146:
        return "MESHPAGER X2";
    case 147:
        return "T CONNECT PRO";
    case 148:
        return "AXIOMETA GENESIS MINI";
    case 149:
        return "MAKERFABS NOMAD TERMINAL";
    case 150:
        return "THINKNODE MX";
    case 151:
        return "NODARA";
    case 152:
        return "HELTEC MESH POCKET V2";
    case 153:
        return "MESHNOLOGY W15";
    case 154:
        return "M5STACK SOLAR NODE";
    case 254:
        return "VIRTUAL NODE";
    case 255:
        return "PRIVATE HW";
    default:
        return nullptr;
    }
}

} // namespace NicheGraphics::InkHUD

#endif
