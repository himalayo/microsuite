#include "tls.hpp"

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <sys/stat.h>

#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <tuple>

#include "platform/platform.hpp"
#include "server.hpp"

namespace tls {
namespace {

const char* TAG = "tls";

// What the files are now: a change to either (renewed, replaced, or a symlink pointed elsewhere) changes it.
using Signature = std::tuple<ino_t, off_t, time_t, long, ino_t, off_t, time_t, long>;

std::optional<Signature> signature(const Files& f) {
    struct stat c{}, k{};
    if (stat(f.cert.c_str(), &c) != 0 || stat(f.key.c_str(), &k) != 0) return std::nullopt;
    return Signature{c.st_ino, c.st_size, c.st_mtim.tv_sec, c.st_mtim.tv_nsec, k.st_ino, k.st_size, k.st_mtim.tv_sec, k.st_mtim.tv_nsec};
}

std::optional<std::string> read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// OpenSSL's errors since the last call, on one line.
std::string errors() {
    std::string out;
    while (const unsigned long e = ERR_get_error()) {
        char buf[256];
        ERR_error_string_n(e, buf, sizeof buf);
        if (!out.empty()) out += "; ";
        out += buf;
    }
    return out.empty() ? "no detail" : out;
}

struct Pem {
    std::string cert, key;
};

// Loads a certificate chain (the server's certificate first) and its key into ctx, and checks that they belong together. Every
// step is on this thread's own SSL_CTX, so no handshake sees it half changed. False with why, if why is given.
bool load(SSL_CTX* ctx, const Pem& pem, std::string* why = nullptr) {
    BIO* cb = BIO_new_mem_buf(pem.cert.data(), int(pem.cert.size()));
    BIO* kb = BIO_new_mem_buf(pem.key.data(), int(pem.key.size()));
    X509* leaf = PEM_read_bio_X509(cb, nullptr, nullptr, nullptr);
    STACK_OF(X509)* chain = sk_X509_new_null();
    while (X509* x = PEM_read_bio_X509(cb, nullptr, nullptr, nullptr)) sk_X509_push(chain, x);
    ERR_clear_error();  // the end of the file, read as an error by the loop above
    EVP_PKEY* key = PEM_read_bio_PrivateKey(kb, nullptr, nullptr, nullptr);
    if (why && !leaf) *why = "no PEM certificate in the certificate file";
    if (why && leaf && !key) *why = "no PEM private key, or an encrypted one, in the key file";
    const bool ok = leaf && key && SSL_CTX_use_certificate(ctx, leaf) == 1 && SSL_CTX_set1_chain(ctx, chain) == 1 &&
                    SSL_CTX_use_PrivateKey(ctx, key) == 1 && SSL_CTX_check_private_key(ctx) == 1;
    EVP_PKEY_free(key);
    sk_X509_pop_free(chain, X509_free);
    X509_free(leaf);
    BIO_free(kb);
    BIO_free(cb);
    return ok;
}

// "CN=hotel.example, until Mar  1 12:00:00 2027 GMT", for the log.
std::string describe(const std::string& cert_pem) {
    BIO* in = BIO_new_mem_buf(cert_pem.data(), int(cert_pem.size()));
    X509* x = PEM_read_bio_X509(in, nullptr, nullptr, nullptr);
    BIO_free(in);
    if (!x) return "?";
    BIO* out = BIO_new(BIO_s_mem());
    X509_NAME_print_ex(out, X509_get_subject_name(x), 0, XN_FLAG_ONELINE & ~ASN1_STRFLGS_ESC_MSB);
    BIO_puts(out, ", until ");
    ASN1_TIME_print(out, X509_get0_notAfter(x));
    if (X509_cmp_current_time(X509_get0_notAfter(x)) < 0) BIO_puts(out, " (EXPIRED)");
    X509_free(x);
    char* data = nullptr;
    const long n = BIO_get_mem_data(out, &data);
    std::string s(data, size_t(n));
    BIO_free(out);
    return s;
}

// The files read and checked on a throwaway SSL_CTX; nothing if they are not a valid pair, with why in error.
std::optional<Pem> read_pair(const Files& f, std::string& error) {
    auto cert = read(f.cert), key = read(f.key);
    if (!cert || !key) {
        error = "cannot read " + (cert ? f.key : f.cert);
        return std::nullopt;
    }
    Pem pem{std::move(*cert), std::move(*key)};
    SSL_CTX* test = SSL_CTX_new(TLS_server_method());
    error.clear();
    const bool ok = test && load(test, pem, &error);
    if (!ok && error.empty()) error = errors();
    ERR_clear_error();
    SSL_CTX_free(test);
    if (!ok) return std::nullopt;
    return pem;
}

Files g_files;
int g_threads = 0;
std::optional<Signature> g_loaded;  // game thread: the files as they were when last loaded
std::optional<Signature> g_refused;  // game thread: the files as they were when last refused, so that is said once
thread_local SSL_CTX* t_ctx = nullptr;

}  // namespace

bool start(const Files& files, int network_threads) {
    g_files = files;
    g_threads = network_threads;
    g_loaded = signature(files);  // before the network threads load them: a change after this is seen by watch()
    std::string error;
    const auto pem = read_pair(files, error);
    if (!pem) {
        std::fprintf(stderr, "TLS: %s and %s: %s\n", files.cert.c_str(), files.key.c_str(), error.c_str());
        return false;
    }
    LOGI(TAG, "certificate %s", describe(pem->cert).c_str());
    return true;
}

void attach(void* ssl_ctx) { t_ctx = static_cast<SSL_CTX*>(ssl_ctx); }

void watch() {
    if (g_files.cert.empty()) return;
    const auto now = signature(g_files);
    if (!now || now == g_loaded) return;  // unchanged, or missing for now (being replaced): keep what is loaded
    std::string error;
    const auto pem = read_pair(g_files, error);
    if (!pem) {
        if (now != g_refused) LOGW(TAG, "%s and %s changed, but do not load (%s): keeping the certificate loaded before",
                                   g_files.cert.c_str(), g_files.key.c_str(), error.c_str());
        g_refused = now;
        return;
    }
    g_loaded = now;
    g_refused.reset();
    for (int i = 0; i < g_threads; i++) {
        server::to_network(i, [pem = *pem] {
            if (!t_ctx || !load(t_ctx, pem)) LOGE(TAG, "reloading the certificate failed: %s", errors().c_str());
        });
    }
    LOGI(TAG, "certificate reloaded: %s", describe(pem->cert).c_str());
}

}  // namespace tls
