#include <mbf/api.h>

static uint32_t checkEquipment(const MbfEquipment* entry) {
    return entry && entry->structSize == sizeof(MbfEquipment) && entry->slots == 2 ? MBF_OK : MBF_INVALID;
}

const MbfApi* mbfTestProvider(void) {
    static const MbfApi table = {sizeof(MbfApi), MBF_API_VERSION, checkEquipment, 0};
    return &table;
}
