#include "unavailablebackend.h"

#include "common/mobilewebviewbackend_p.h"

MobileWebViewBackendPrivate *createPlatformBackend(MobileWebViewBackend *q)
{
    return createUnavailableBackend(q);
}
