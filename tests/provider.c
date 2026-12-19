#include <mbf/api.h>

const MbfApi* mbfTestProvider(void) {
    static const MbfApi table = {sizeof(MbfApi), MBF_API_VERSION};
    return &table;
}
