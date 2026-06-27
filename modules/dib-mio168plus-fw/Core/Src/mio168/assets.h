#include <stdint.h>

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-module.h"

enum DataEnum {
    BB3P_CUSTOM_FIELD_TAG_VAR1 = BB3P_CUSTOM_FIELD_TAG_START + 0,
    BB3P_CUSTOM_FIELD_TAG_AIN1 = BB3P_CUSTOM_FIELD_TAG_START + 1,
    BB3P_CUSTOM_FIELD_TAG_AIN2 = BB3P_CUSTOM_FIELD_TAG_START + 2,
    BB3P_CUSTOM_FIELD_TAG_AIN3 = BB3P_CUSTOM_FIELD_TAG_START + 3,
    BB3P_CUSTOM_FIELD_TAG_AIN4 = BB3P_CUSTOM_FIELD_TAG_START + 4
};

extern const uint8_t assets[1383];