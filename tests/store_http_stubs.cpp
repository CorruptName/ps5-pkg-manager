// The resident codec test uses mock HTTP. A real platform HTTP call is a bug.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
extern "C" {
int sceNetPoolCreate(const char *, int, int) { std::abort(); }
int sceNetPoolDestroy(int) { std::abort(); }
int sceSslInit(std::size_t) { std::abort(); }
int sceSslTerm(int) { std::abort(); }
int sceHttpInit(int, int, std::size_t) { std::abort(); }
int sceHttpTerm(int) { std::abort(); }
int sceHttpCreateTemplate(int, const char *, int, int) { std::abort(); }
int sceHttpDeleteTemplate(int) { std::abort(); }
int sceHttpSetAutoRedirect(int, int) { std::abort(); }
int sceHttpSetResolveTimeOut(int, std::uint32_t) { std::abort(); }
int sceHttpSetConnectTimeOut(int, std::uint32_t) { std::abort(); }
int sceHttpSetSendTimeOut(int, std::uint32_t) { std::abort(); }
int sceHttpSetRecvTimeOut(int, std::uint32_t) { std::abort(); }
int sceHttpCreateConnectionWithURL(int, const char *, int) { std::abort(); }
int sceHttpDeleteConnection(int) { std::abort(); }
int sceHttpCreateRequestWithURL(int, int, const char *, std::uint64_t) { std::abort(); }
int sceHttpDeleteRequest(int) { std::abort(); }
int sceHttpAddRequestHeader(int, const char *, const char *, std::uint32_t) { std::abort(); }
int sceHttpSendRequest(int, const void *, std::size_t) { std::abort(); }
int sceHttpGetStatusCode(int, int *) { std::abort(); }
int sceHttpReadData(int, void *, std::size_t) { std::abort(); }
}
