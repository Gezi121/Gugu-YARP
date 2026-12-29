#include "gugu_avb.h"
#include "gugu_avb_keys.h"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/fs.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <memory>
#include <set>
#include <sstream>

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/sha.h>

namespace gugu_avb {

namespace {

constexpr uint64_t kBlockSize = 4096;
constexpr size_t kHeaderSize = 256;
constexpr size_t kFooterSize = 64;
constexpr size_t kStreamChunk = 1024 * 1024;  // 1 MiB streaming buffer

struct EvpPkeyDeleter {
  void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); }
};
struct BioDeleter {
  void operator()(BIO* b) const { BIO_free(b); }
};
struct BnDeleter {
  void operator()(BIGNUM* b) const { BN_free(b); }
};
struct BnCtxDeleter {
  void operator()(BN_CTX* c) const { BN_CTX_free(c); }
};
struct EvpMdCtxDeleter {
  void operator()(EVP_MD_CTX* c) const { EVP_MD_CTX_free(c); }
};
struct RsaDeleter {
  void operator()(RSA* r) const { RSA_free(r); }
};

using UniquePkey = std::unique_ptr<EVP_PKEY, EvpPkeyDeleter>;
using UniqueBio = std::unique_ptr<BIO, BioDeleter>;
using UniqueBn = std::unique_ptr<BIGNUM, BnDeleter>;
using UniqueBnCtx = std::unique_ptr<BN_CTX, BnCtxDeleter>;
using UniqueMdCtx = std::unique_ptr<EVP_MD_CTX, EvpMdCtxDeleter>;
using UniqueRsa = std::unique_ptr<RSA, RsaDeleter>;

uint32_t read_be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint64_t read_be64(const uint8_t* p) {
  return (static_cast<uint64_t>(read_be32(p)) << 32) | static_cast<uint64_t>(read_be32(p + 4));
}

void write_be32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[3] = static_cast<uint8_t>(v & 0xFF);
}

void write_be64(uint8_t* p, uint64_t v) {
  write_be32(p, static_cast<uint32_t>(v >> 32));
  write_be32(p + 4, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
}

uint64_t round_up(uint64_t v, uint64_t align) {
  return ((v + align - 1) / align) * align;
}

std::string to_hex(const uint8_t* data, size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(len * 2);
  for (size_t i = 0; i < len; ++i) {
    out.push_back(kHex[(data[i] >> 4) & 0xF]);
    out.push_back(kHex[data[i] & 0xF]);
  }
  return out;
}

std::string sha1_hex(const uint8_t* data, size_t len) {
  uint8_t digest[SHA_DIGEST_LENGTH];
  SHA1(data, len, digest);
  return to_hex(digest, SHA_DIGEST_LENGTH);
}

bool is_sha512_alg(uint32_t alg) {
  return alg == 4 || alg == 5 || alg == 6;
}

size_t hash_size_for(uint32_t alg) {
  switch (alg) {
    case 0: return 0;
    case 1: case 2: case 3: return 32;
    case 4: case 5: case 6: return 64;
    default: return 0;
  }
}

size_t sig_size_for(uint32_t alg) {
  switch (alg) {
    case 0: return 0;
    case 1: case 4: return 256;
    case 2: case 5: return 512;
    case 3: case 6: return 1024;
    default: return 0;
  }
}

uint64_t query_file_or_block_size(int fd) {
  struct stat st{};
  if (fstat(fd, &st) != 0) return 0;
  if (S_ISREG(st.st_mode)) return static_cast<uint64_t>(st.st_size);
#ifdef BLKGETSIZE64
  if (S_ISBLK(st.st_mode)) {
    uint64_t sz = 0;
    if (ioctl(fd, BLKGETSIZE64, &sz) == 0) return sz;
  }
#endif
  off_t end = lseek(fd, 0, SEEK_END);
  return end > 0 ? static_cast<uint64_t>(end) : 0;
}

bool pread_exact(int fd, uint64_t offset, uint8_t* buf, size_t len) {
  size_t done = 0;
  while (done < len) {
    ssize_t n = pread(fd, buf + done, len - done, static_cast<off_t>(offset + done));
    if (n <= 0) return false;
    done += static_cast<size_t>(n);
  }
  return true;
}

bool write_all(int fd, const uint8_t* buf, size_t len) {
  size_t done = 0;
  while (done < len) {
    ssize_t n = write(fd, buf + done, len - done);
    if (n <= 0) return false;
    done += static_cast<size_t>(n);
  }
  return true;
}

bool write_zeros(int fd, uint64_t count) {
  static const std::vector<uint8_t> kZeroBuf(65536, 0);
  while (count > 0) {
    size_t chunk = static_cast<size_t>(std::min<uint64_t>(count, kZeroBuf.size()));
    if (!write_all(fd, kZeroBuf.data(), chunk)) return false;
    count -= chunk;
  }
  return true;
}

struct ParsedHeader {
  uint32_t major = 0;
  uint32_t minor = 0;
  uint64_t auth_size = 0;
  uint64_t aux_size = 0;
  uint32_t algo = 0;
  uint64_t hash_off = 0;
  uint64_t hash_size = 0;
  uint64_t sig_off = 0;
  uint64_t sig_size = 0;
  uint64_t pk_off = 0;
  uint64_t pk_size = 0;
  uint64_t pkmd_off = 0;
  uint64_t pkmd_size = 0;
  uint64_t desc_off = 0;
  uint64_t desc_size = 0;
  uint64_t rollback = 0;
  uint32_t flags = 0;
  uint32_t rollback_loc = 0;
  std::string release_string;
};

bool parse_vbmeta_header(const uint8_t hdr[kHeaderSize], ParsedHeader* out) {
  if (std::memcmp(hdr, "AVB0", 4) != 0) return false;
  out->major = read_be32(hdr + 4);
  out->minor = read_be32(hdr + 8);
  out->auth_size = read_be64(hdr + 12);
  out->aux_size = read_be64(hdr + 20);
  out->algo = read_be32(hdr + 28);
  out->hash_off = read_be64(hdr + 32);
  out->hash_size = read_be64(hdr + 40);
  out->sig_off = read_be64(hdr + 48);
  out->sig_size = read_be64(hdr + 56);
  out->pk_off = read_be64(hdr + 64);
  out->pk_size = read_be64(hdr + 72);
  out->pkmd_off = read_be64(hdr + 80);
  out->pkmd_size = read_be64(hdr + 88);
  out->desc_off = read_be64(hdr + 96);
  out->desc_size = read_be64(hdr + 104);
  out->rollback = read_be64(hdr + 112);
  out->flags = read_be32(hdr + 120);
  out->rollback_loc = read_be32(hdr + 124);
  size_t rel_len = 0;
  while (rel_len < 48 && hdr[128 + rel_len] != 0) ++rel_len;
  out->release_string.assign(reinterpret_cast<const char*>(hdr + 128), rel_len);
  return true;
}

UniquePkey load_private_key(const std::string& pem_path, std::string* err) {
  UniqueBio bio;
  if (pem_path.empty()) {
    bio.reset(BIO_new_mem_buf(kAospTestkeyRsa4096Pem, -1));
  } else {
    bio.reset(BIO_new_file(pem_path.c_str(), "rb"));
  }
  if (!bio) {
    if (err) *err = "Failed to open RSA key PEM: " + (pem_path.empty() ? "<builtin>" : pem_path);
    return nullptr;
  }
  UniquePkey pkey(PEM_read_bio_PrivateKey(bio.get(), nullptr, nullptr, nullptr));
  if (!pkey) {
    if (err) *err = "Failed to parse RSA private key PEM";
    return nullptr;
  }
  return pkey;
}

// Encode AvbRSAPublicKeyHeader + modulus + rr (big-endian) from EVP_PKEY.
bool encode_avb_pubkey(EVP_PKEY* pkey, std::vector<uint8_t>* out, uint32_t* bits_out,
                       std::string* err) {
  const BIGNUM* n_ptr = nullptr;
  const BIGNUM* e_ptr = nullptr;
#if OPENSSL_VERSION_NUMBER >= 0x30000000L && !defined(OPENSSL_IS_BORINGSSL)
  BIGNUM* n_tmp = nullptr;
  BIGNUM* e_tmp = nullptr;
  if (!EVP_PKEY_get_bn_param(pkey, "n", &n_tmp) || !EVP_PKEY_get_bn_param(pkey, "e", &e_tmp)) {
    BN_free(n_tmp);
    BN_free(e_tmp);
    if (err) *err = "Key is not RSA";
    return false;
  }
  UniqueBn n_guard(n_tmp), e_guard(e_tmp);
  n_ptr = n_tmp;
  e_ptr = e_tmp;
#else
  const RSA* rsa = EVP_PKEY_get0_RSA(pkey);
  if (!rsa) {
    if (err) *err = "Key is not RSA";
    return false;
  }
  RSA_get0_key(rsa, &n_ptr, &e_ptr, nullptr);
#endif
  (void)e_ptr;
  int bits = BN_num_bits(n_ptr);
  if (bits != 2048 && bits != 4096 && bits != 8192) {
    if (err) *err = "Unsupported RSA bit length: " + std::to_string(bits);
    return false;
  }
  size_t mod_bytes = static_cast<size_t>(bits / 8);

  UniqueBnCtx ctx(BN_CTX_new());
  UniqueBn b32(BN_new()), n0inv_bn(BN_new()), r_bn(BN_new()), rr_bn(BN_new()), two_bits(BN_new());
  BN_one(b32.get());
  BN_lshift(b32.get(), b32.get(), 32);

  // n0inv = (-n^-1) mod 2^32
  if (!BN_mod_inverse(n0inv_bn.get(), n_ptr, b32.get(), ctx.get())) {
    if (err) *err = "BN_mod_inverse failed";
    return false;
  }
  BN_sub(n0inv_bn.get(), b32.get(), n0inv_bn.get());
  uint32_t n0inv = static_cast<uint32_t>(BN_get_word(n0inv_bn.get()) & 0xFFFFFFFFULL);

  // rr = 2^(2*bits) mod n
  BN_one(two_bits.get());
  BN_lshift(two_bits.get(), two_bits.get(), 2 * bits);
  if (!BN_mod(rr_bn.get(), two_bits.get(), n_ptr, ctx.get())) {
    if (err) *err = "BN_mod(rr) failed";
    return false;
  }

  out->assign(8 + 2 * mod_bytes, 0);
  write_be32(out->data(), static_cast<uint32_t>(bits));
  write_be32(out->data() + 4, n0inv);
  BN_bn2binpad(n_ptr, out->data() + 8, static_cast<int>(mod_bytes));
  BN_bn2binpad(rr_bn.get(), out->data() + 8 + mod_bytes, static_cast<int>(mod_bytes));
  if (bits_out) *bits_out = static_cast<uint32_t>(bits);
  return true;
}

// Reconstruct EVP_PKEY public key from AVB pubkey blob (exponent = 65537 per libavb spec).
UniquePkey decode_avb_pubkey(const uint8_t* pk, size_t pk_len) {
  if (pk_len < 8) return nullptr;
  uint32_t bits = read_be32(pk);
  if (bits != 2048 && bits != 4096 && bits != 8192) return nullptr;
  size_t mod_bytes = bits / 8;
  if (pk_len < 8 + mod_bytes) return nullptr;

  BIGNUM* n = BN_bin2bn(pk + 8, static_cast<int>(mod_bytes), nullptr);
  BIGNUM* e = BN_new();
  if (!n || !e || !BN_set_word(e, 65537)) {
    BN_free(n);
    BN_free(e);
    return nullptr;
  }
  RSA* rsa = RSA_new();
  if (!rsa || !RSA_set0_key(rsa, n, e, nullptr)) {
    RSA_free(rsa);
    BN_free(n);
    BN_free(e);
    return nullptr;
  }
  UniquePkey pkey(EVP_PKEY_new());
  if (!pkey || !EVP_PKEY_assign_RSA(pkey.get(), rsa)) {
    RSA_free(rsa);
    return nullptr;
  }
  return pkey;
}

bool verify_vbmeta_signature(const uint8_t hdr[kHeaderSize], const ParsedHeader& h,
                             const std::vector<uint8_t>& auth, const std::vector<uint8_t>& aux) {
  if (h.algo == 0) return true;
  if (h.algo < 1 || h.algo > 6) return false;
  if (h.hash_off + h.hash_size > auth.size() || h.sig_off + h.sig_size > auth.size()) return false;
  if (h.pk_off + h.pk_size > aux.size() || h.pk_size < 8) return false;

  const EVP_MD* md = is_sha512_alg(h.algo) ? EVP_sha512() : EVP_sha256();
  uint8_t digest[EVP_MAX_MD_SIZE];
  unsigned int digest_len = 0;
  UniqueMdCtx mctx(EVP_MD_CTX_new());
  if (!mctx || !EVP_DigestInit_ex(mctx.get(), md, nullptr) ||
      !EVP_DigestUpdate(mctx.get(), hdr, kHeaderSize) ||
      !EVP_DigestUpdate(mctx.get(), aux.data(), aux.size()) ||
      !EVP_DigestFinal_ex(mctx.get(), digest, &digest_len)) {
    return false;
  }
  if (digest_len != h.hash_size ||
      std::memcmp(digest, auth.data() + h.hash_off, h.hash_size) != 0) {
    return false;
  }

  UniquePkey pub = decode_avb_pubkey(aux.data() + h.pk_off, h.pk_size);
  if (!pub) return false;

  UniqueMdCtx vctx(EVP_MD_CTX_new());
  if (!vctx || !EVP_DigestVerifyInit(vctx.get(), nullptr, md, nullptr, pub.get()) ||
      !EVP_DigestVerifyUpdate(vctx.get(), hdr, kHeaderSize) ||
      !EVP_DigestVerifyUpdate(vctx.get(), aux.data(), aux.size())) {
    return false;
  }
  return EVP_DigestVerifyFinal(vctx.get(), auth.data() + h.sig_off, h.sig_size) == 1;
}

bool compute_stream_digest(int fd, uint64_t payload_size, const std::string& hash_alg,
                           const std::vector<uint8_t>& salt, std::vector<uint8_t>* out) {
  const EVP_MD* md = nullptr;
  std::string lower = hash_alg;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower.empty() || lower == "sha256" || lower == "sha-256") {
    md = EVP_sha256();
  } else if (lower == "sha512" || lower == "sha-512") {
    md = EVP_sha512();
  } else {
    return false;
  }

  UniqueMdCtx ctx(EVP_MD_CTX_new());
  if (!ctx || !EVP_DigestInit_ex(ctx.get(), md, nullptr)) return false;
  if (!salt.empty() && !EVP_DigestUpdate(ctx.get(), salt.data(), salt.size())) return false;

  std::vector<uint8_t> buf(kStreamChunk);
  uint64_t pos = 0;
  while (pos < payload_size) {
    size_t want = static_cast<size_t>(std::min<uint64_t>(buf.size(), payload_size - pos));
    if (!pread_exact(fd, pos, buf.data(), want)) return false;
    if (!EVP_DigestUpdate(ctx.get(), buf.data(), want)) return false;
    pos += want;
  }

  uint8_t digest[EVP_MAX_MD_SIZE];
  unsigned int dlen = 0;
  if (!EVP_DigestFinal_ex(ctx.get(), digest, &dlen)) return false;
  out->assign(digest, digest + dlen);
  return true;
}

std::vector<DescriptorInfo> parse_descriptors(const std::vector<uint8_t>& aux, uint64_t desc_off,
                                              uint64_t desc_size) {
  std::vector<DescriptorInfo> out;
  if (desc_off + desc_size > aux.size()) return out;
  size_t pos = static_cast<size_t>(desc_off);
  size_t end = static_cast<size_t>(desc_off + desc_size);

  while (pos + 16 <= end) {
    uint64_t tag = read_be64(aux.data() + pos);
    uint64_t nb = read_be64(aux.data() + pos + 8);
    if (nb == 0 || nb > end - pos - 16) break;
    uint64_t total = 16 + round_up(nb, 8);
    if (total <= 16 || pos + total > end) break;

    DescriptorInfo d;
    d.tag = tag;
    d.raw.assign(aux.begin() + pos, aux.begin() + pos + total);
    const uint8_t* body = aux.data() + pos + 16;
    size_t body_len = static_cast<size_t>(total - 16);

    if (tag == 0 && body_len >= 16) {
      uint64_t klen = read_be64(body);
      uint64_t vlen = read_be64(body + 8);
      if (16 + klen + 1 + vlen <= body_len) {
        d.prop_key.assign(reinterpret_cast<const char*>(body + 16), static_cast<size_t>(klen));
        d.prop_value.assign(reinterpret_cast<const char*>(body + 16 + klen + 1),
                            static_cast<size_t>(vlen));
      }
    } else if (tag == 1 && body_len >= 164) {
      uint32_t nlen = read_be32(body + 88);
      if (164 + nlen <= body_len) {
        d.partition_name.assign(reinterpret_cast<const char*>(body + 164), nlen);
      }
    } else if (tag == 2 && body_len >= 116) {
      d.image_size = read_be64(body);
      size_t alen = 0;
      while (alen < 32 && body[8 + alen] != 0) ++alen;
      d.hash_algorithm.assign(reinterpret_cast<const char*>(body + 8), alen);
      uint32_t nlen = read_be32(body + 40);
      uint32_t slen = read_be32(body + 44);
      uint32_t dlen = read_be32(body + 48);
      d.flags = read_be32(body + 52);
      if (116ULL + nlen + slen + dlen <= body_len) {
        const uint8_t* p = body + 116;
        d.partition_name.assign(reinterpret_cast<const char*>(p), nlen);
        d.salt.assign(p + nlen, p + nlen + slen);
        d.digest.assign(p + nlen + slen, p + nlen + slen + dlen);
      }
    } else if (tag == 4 && body_len >= 76) {
      d.rollback_index_location = read_be32(body);
      uint32_t nlen = read_be32(body + 4);
      uint32_t pklen = read_be32(body + 8);
      d.flags = read_be32(body + 12);
      if (76ULL + nlen + pklen <= body_len) {
        const uint8_t* p = body + 76;
        d.partition_name.assign(reinterpret_cast<const char*>(p), nlen);
        d.public_key.assign(p + nlen, p + nlen + pklen);
        if (!d.public_key.empty()) {
          d.public_key_sha1 = sha1_hex(d.public_key.data(), d.public_key.size());
        }
      }
    }
    out.push_back(std::move(d));
    pos += static_cast<size_t>(total);
  }
  return out;
}

std::vector<uint8_t> encode_hash_descriptor(const std::string& partition_name, uint64_t image_size,
                                            const std::string& hash_alg,
                                            const std::vector<uint8_t>& salt,
                                            const std::vector<uint8_t>& digest,
                                            uint32_t flags = 0) {
  size_t body_len = 116 + partition_name.size() + salt.size() + digest.size();
  size_t nb = static_cast<size_t>(round_up(body_len, 8));
  std::vector<uint8_t> out(16 + nb, 0);
  write_be64(out.data(), 2);
  write_be64(out.data() + 8, nb);
  uint8_t* body = out.data() + 16;
  write_be64(body, image_size);
  std::memcpy(body + 8, hash_alg.data(), std::min<size_t>(32, hash_alg.size()));
  write_be32(body + 40, static_cast<uint32_t>(partition_name.size()));
  write_be32(body + 44, static_cast<uint32_t>(salt.size()));
  write_be32(body + 48, static_cast<uint32_t>(digest.size()));
  write_be32(body + 52, flags);
  uint8_t* p = body + 116;
  std::memcpy(p, partition_name.data(), partition_name.size());
  p += partition_name.size();
  if (!salt.empty()) {
    std::memcpy(p, salt.data(), salt.size());
    p += salt.size();
  }
  if (!digest.empty()) {
    std::memcpy(p, digest.data(), digest.size());
  }
  return out;
}

std::vector<uint8_t> encode_chain_descriptor(const std::string& partition_name,
                                             uint32_t rollback_index_location,
                                             const std::vector<uint8_t>& pubkey,
                                             uint32_t flags = 0) {
  size_t body_len = 76 + partition_name.size() + pubkey.size();
  size_t nb = static_cast<size_t>(round_up(body_len, 8));
  std::vector<uint8_t> out(16 + nb, 0);
  write_be64(out.data(), 4);
  write_be64(out.data() + 8, nb);
  uint8_t* body = out.data() + 16;
  write_be32(body, rollback_index_location);
  write_be32(body + 4, static_cast<uint32_t>(partition_name.size()));
  write_be32(body + 8, static_cast<uint32_t>(pubkey.size()));
  write_be32(body + 12, flags);
  uint8_t* p = body + 76;
  std::memcpy(p, partition_name.data(), partition_name.size());
  p += partition_name.size();
  std::memcpy(p, pubkey.data(), pubkey.size());
  return out;
}

std::vector<uint8_t> encode_footer(uint64_t orig_size, uint64_t vbmeta_off, uint64_t vbmeta_sz) {
  std::vector<uint8_t> f(kFooterSize, 0);
  std::memcpy(f.data(), "AVBf", 4);
  write_be32(f.data() + 4, 1);
  write_be32(f.data() + 8, 0);
  write_be64(f.data() + 12, orig_size);
  write_be64(f.data() + 20, vbmeta_off);
  write_be64(f.data() + 28, vbmeta_sz);
  return f;
}

bool build_vbmeta_blob(const std::vector<std::vector<uint8_t>>& descriptors, EVP_PKEY* pkey,
                       uint32_t alg_id, uint64_t rollback_index, uint32_t flags,
                       uint32_t rollback_index_location, uint32_t minor_ver,
                       std::vector<uint8_t>* out, std::string* pk_sha1_out, std::string* err) {
  std::vector<uint8_t> desc_bytes;
  for (const auto& d : descriptors) desc_bytes.insert(desc_bytes.end(), d.begin(), d.end());

  std::vector<uint8_t> pub;
  if (alg_id != 0) {
    uint32_t bits = 0;
    if (!encode_avb_pubkey(pkey, &pub, &bits, err)) return false;
    if (pk_sha1_out) *pk_sha1_out = sha1_hex(pub.data(), pub.size());
  }

  size_t hsz = hash_size_for(alg_id);
  size_t ssz = sig_size_for(alg_id);
  uint64_t auth_size = round_up(hsz + ssz, 64);
  uint64_t aux_size = round_up(desc_bytes.size() + pub.size(), 64);

  uint8_t hdr[kHeaderSize];
  std::memset(hdr, 0, sizeof(hdr));
  std::memcpy(hdr, "AVB0", 4);
  write_be32(hdr + 4, 1);
  write_be32(hdr + 8, minor_ver);
  write_be64(hdr + 12, auth_size);
  write_be64(hdr + 20, aux_size);
  write_be32(hdr + 28, alg_id);
  write_be64(hdr + 32, 0);
  write_be64(hdr + 40, hsz);
  write_be64(hdr + 48, hsz);
  write_be64(hdr + 56, ssz);
  write_be64(hdr + 64, desc_bytes.size());
  write_be64(hdr + 72, pub.size());
  write_be64(hdr + 80, desc_bytes.size() + pub.size());
  write_be64(hdr + 88, 0);
  write_be64(hdr + 96, 0);
  write_be64(hdr + 104, desc_bytes.size());
  write_be64(hdr + 112, rollback_index);
  write_be32(hdr + 120, flags);
  write_be32(hdr + 124, rollback_index_location);
  const char* rel = "avbtool 1.3.0";
  std::memcpy(hdr + 128, rel, std::strlen(rel));

  std::vector<uint8_t> aux(static_cast<size_t>(aux_size), 0);
  if (!desc_bytes.empty()) std::memcpy(aux.data(), desc_bytes.data(), desc_bytes.size());
  if (!pub.empty()) std::memcpy(aux.data() + desc_bytes.size(), pub.data(), pub.size());

  std::vector<uint8_t> auth(static_cast<size_t>(auth_size), 0);
  if (alg_id != 0) {
    const EVP_MD* md = is_sha512_alg(alg_id) ? EVP_sha512() : EVP_sha256();
    uint8_t digest[EVP_MAX_MD_SIZE];
    unsigned int dlen = 0;
    UniqueMdCtx mctx(EVP_MD_CTX_new());
    if (!mctx || !EVP_DigestInit_ex(mctx.get(), md, nullptr) ||
        !EVP_DigestUpdate(mctx.get(), hdr, kHeaderSize) ||
        !EVP_DigestUpdate(mctx.get(), aux.data(), aux.size()) ||
        !EVP_DigestFinal_ex(mctx.get(), digest, &dlen) || dlen != hsz) {
      if (err) *err = "Failed to hash vbmeta";
      return false;
    }
    std::memcpy(auth.data(), digest, hsz);

    UniqueMdCtx sctx(EVP_MD_CTX_new());
    size_t sig_len = ssz;
    std::vector<uint8_t> sig(ssz, 0);
    if (!sctx || !EVP_DigestSignInit(sctx.get(), nullptr, md, nullptr, pkey) ||
        !EVP_DigestSignUpdate(sctx.get(), hdr, kHeaderSize) ||
        !EVP_DigestSignUpdate(sctx.get(), aux.data(), aux.size()) ||
        !EVP_DigestSignFinal(sctx.get(), sig.data(), &sig_len) || sig_len != ssz) {
      if (err) *err = "RSA signing of vbmeta failed";
      return false;
    }
    std::memcpy(auth.data() + hsz, sig.data(), ssz);
  }

  out->clear();
  out->reserve(kHeaderSize + auth.size() + aux.size());
  out->insert(out->end(), hdr, hdr + kHeaderSize);
  out->insert(out->end(), auth.begin(), auth.end());
  out->insert(out->end(), aux.begin(), aux.end());
  return true;
}

uint32_t alg_for_key_bits(uint32_t bits, bool sha512 = false) {
  if (bits == 2048) return sha512 ? 4 : 1;
  if (bits == 8192) return sha512 ? 6 : 3;
  return sha512 ? 5 : 2;  // 4096 default
}

}  // namespace

const char* algorithm_name(uint32_t alg) {
  switch (alg) {
    case 0: return "NONE";
    case 1: return "SHA256_RSA2048";
    case 2: return "SHA256_RSA4096";
    case 3: return "SHA256_RSA8192";
    case 4: return "SHA512_RSA2048";
    case 5: return "SHA512_RSA4096";
    case 6: return "SHA512_RSA8192";
    default: return "UNKNOWN";
  }
}

const char* verdict_name(PreflightVerdict v) {
  switch (v) {
    case PreflightVerdict::SAFE_GREEN: return "SAFE_GREEN";
    case PreflightVerdict::NEEDS_SIGN_CHAINED: return "NEEDS_SIGN_CHAINED";
    case PreflightVerdict::NEEDS_SIGN_NONCHAINED: return "NEEDS_SIGN_NONCHAINED";
    case PreflightVerdict::DANGER_RED: return "DANGER_RED";
  }
  return "DANGER_RED";
}

std::string normalize_partition_name(const std::string& raw) {
  std::string s = raw;
  auto slash = s.find_last_of('/');
  if (slash != std::string::npos) s = s.substr(slash + 1);
  if (s.size() > 4 && s.substr(s.size() - 4) == ".img") s.resize(s.size() - 4);
  if (s.size() > 2 && (s.substr(s.size() - 2) == "_a" || s.substr(s.size() - 2) == "_b")) {
    s.resize(s.size() - 2);
  }
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

bool is_avb_protected_partition(const std::string& partition_name) {
  std::string n = normalize_partition_name(partition_name);
  return n == "boot" || n == "init_boot" || n == "vendor_boot" || n == "dtbo" ||
         n == "recovery" || n == "vbmeta" || n == "vbmeta_system" || n == "vbmeta_vendor";
}

uint64_t default_y700_partition_size(const std::string& partition_name) {
  std::string n = normalize_partition_name(partition_name);
  if (n == "boot") return 96ULL * 1024 * 1024;          // 100,663,296
  if (n == "init_boot") return 8ULL * 1024 * 1024;      // 8,388,608
  if (n == "vendor_boot") return 96ULL * 1024 * 1024;   // 100,663,296
  if (n == "dtbo") return 32ULL * 1024 * 1024;          // 33,554,432
  if (n == "recovery") return 100ULL * 1024 * 1024;     // 104,857,600
  if (n == "vbmeta" || n == "vbmeta_system" || n == "vbmeta_vendor") return 65536ULL;
  return 0;
}

ImageAvbInfo inspect_image(const std::string& path) {
  ImageAvbInfo info;
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    info.error = "Cannot open file: " + path;
    return info;
  }
  info.valid_file = true;
  info.file_size = query_file_or_block_size(fd);
  if (info.file_size < 64) {
    close(fd);
    info.error = "File too small";
    return info;
  }

  uint64_t vb_off = 0;
  uint64_t vb_sz = 0;
  bool found = false;

  // 1) Check standalone AVB0 at offset 0 (vbmeta / vbmeta_system / vbmeta_vendor).
  uint8_t head4[4];
  if (info.file_size >= kHeaderSize && pread_exact(fd, 0, head4, 4) &&
      std::memcmp(head4, "AVB0", 4) == 0) {
    found = true;
    info.is_footer = false;
    vb_off = 0;
    vb_sz = info.file_size;
    info.original_image_size = info.file_size;
  }

  // 2) Check AVBf footer at EOF.
  if (!found && info.file_size >= kFooterSize) {
    uint8_t ftr[kFooterSize];
    if (pread_exact(fd, info.file_size - kFooterSize, ftr, kFooterSize) &&
        std::memcmp(ftr, "AVBf", 4) == 0) {
      uint64_t orig = read_be64(ftr + 12);
      uint64_t voff = read_be64(ftr + 20);
      uint64_t vsz = read_be64(ftr + 28);
      if (orig > 0 && orig <= info.file_size - kFooterSize && voff >= orig && vsz >= kHeaderSize &&
          voff + vsz <= info.file_size - kFooterSize) {
        found = true;
        info.is_footer = true;
        info.original_image_size = orig;
        vb_off = voff;
        vb_sz = vsz;
      } else {
        info.error = "Malformed AVBf footer bounds";
        close(fd);
        return info;
      }
    }
  }

  if (!found) {
    info.has_avb = false;
    info.original_image_size = info.file_size;
    close(fd);
    return info;
  }

  uint8_t hdr[kHeaderSize];
  ParsedHeader h;
  if (!pread_exact(fd, vb_off, hdr, kHeaderSize) || !parse_vbmeta_header(hdr, &h)) {
    info.error = "Invalid AVB0 header";
    close(fd);
    return info;
  }
  if (kHeaderSize + h.auth_size + h.aux_size > vb_sz || h.auth_size > 1024 * 1024 ||
      h.aux_size > 8 * 1024 * 1024) {
    info.error = "VBMeta block sizes out of bounds";
    close(fd);
    return info;
  }

  std::vector<uint8_t> auth(static_cast<size_t>(h.auth_size));
  std::vector<uint8_t> aux(static_cast<size_t>(h.aux_size));
  if ((!auth.empty() && !pread_exact(fd, vb_off + kHeaderSize, auth.data(), auth.size())) ||
      (!aux.empty() &&
       !pread_exact(fd, vb_off + kHeaderSize + h.auth_size, aux.data(), aux.size()))) {
    info.error = "Failed reading AVB auth/aux blocks";
    close(fd);
    return info;
  }

  info.has_avb = true;
  info.vbmeta_offset = vb_off;
  info.vbmeta_size = kHeaderSize + h.auth_size + h.aux_size;
  info.algorithm = h.algo;
  info.algorithm_name = algorithm_name(h.algo);
  info.is_signed = (h.algo != 0);
  info.rollback_index = h.rollback;
  info.flags = h.flags;
  info.rollback_index_location = h.rollback_loc;
  info.release_string = h.release_string;

  if (h.pk_size >= 8 && h.pk_off + h.pk_size <= aux.size()) {
    info.key_bits = read_be32(aux.data() + h.pk_off);
    info.public_key_sha1 = sha1_hex(aux.data() + h.pk_off, static_cast<size_t>(h.pk_size));
    info.is_aosp_testkey = (info.public_key_sha1 == kY700AospTestkeySha1);
  }

  info.sig_verified = verify_vbmeta_signature(hdr, h, auth, aux);
  info.descriptors = parse_descriptors(aux, h.desc_off, h.desc_size);

  // Extract common build properties & verify hash descriptor payload digest if footer image.
  info.payload_hash_verified = !info.is_footer;  // standalone vbmeta has no local payload
  for (const auto& d : info.descriptors) {
    if (d.tag == 0) {
      if (d.prop_key.find(".os_version") != std::string::npos && info.os_version.empty())
        info.os_version = d.prop_value;
      if (d.prop_key.find(".security_patch") != std::string::npos && info.security_patch.empty())
        info.security_patch = d.prop_value;
      if (d.prop_key.find(".fingerprint") != std::string::npos && info.fingerprint.empty())
        info.fingerprint = d.prop_value;
    } else if (d.tag == 2 && info.is_footer) {
      std::vector<uint8_t> calc;
      if (d.image_size <= info.original_image_size &&
          compute_stream_digest(fd, d.image_size, d.hash_algorithm, d.salt, &calc) &&
          calc == d.digest) {
        info.payload_hash_verified = true;
      } else {
        info.payload_hash_verified = false;
      }
    }
  }

  close(fd);
  return info;
}

PreflightReport preflight_check(const std::string& image_path,
                                const std::string& target_partition,
                                const std::string& live_vbmeta_path,
                                const std::string& live_partition_path) {
  PreflightReport rep;
  rep.target_partition = normalize_partition_name(target_partition);
  rep.image_info = inspect_image(image_path);

  if (!rep.image_info.valid_file) {
    rep.verdict = PreflightVerdict::DANGER_RED;
    rep.summary = "Cannot read image file: " + rep.image_info.error;
    rep.recommendation = "Check file path and storage permissions.";
    return rep;
  }

  // Size check against live block device or Y700 default partition table.
  uint64_t part_limit = default_y700_partition_size(rep.target_partition);
  if (!live_partition_path.empty()) {
    int fd = open(live_partition_path.c_str(), O_RDONLY);
    if (fd >= 0) {
      uint64_t live_sz = query_file_or_block_size(fd);
      close(fd);
      if (live_sz > 0) part_limit = live_sz;
    }
  }
  if (part_limit > 0 && rep.image_info.file_size > part_limit) {
    rep.image_size_ok = false;
    rep.verdict = PreflightVerdict::DANGER_RED;
    rep.summary = "Image exceeds partition size (" + std::to_string(rep.image_info.file_size) +
                  " > " + std::to_string(part_limit) + " bytes)";
    rep.recommendation = "Refuse to flash oversized image.";
    return rep;
  }

  // Standalone vbmeta / vbmeta_system / vbmeta_vendor strict TB322FC topology & signature audit!
  if (rep.target_partition == "vbmeta" || rep.target_partition == "vbmeta_system" ||
      rep.target_partition == "vbmeta_vendor") {
    if (!rep.image_info.has_avb || rep.image_info.is_footer) {
      rep.verdict = PreflightVerdict::DANGER_RED;
      rep.summary = "无效独立 AVB0 校验表（头部损坏）-> 必爆红！";
      rep.recommendation = "严禁刷入损坏的 vbmeta，请先用原厂或已验签 vbmeta 恢复。";
      return rep;
    }
    if (!rep.image_info.is_signed || !rep.image_info.sig_verified ||
        !rep.image_info.is_aosp_testkey) {
      rep.verdict = PreflightVerdict::NEEDS_SIGN_CHAINED;
      rep.summary = "公钥或签名异常 (key=" +
                    rep.image_info.public_key_sha1.substr(0, 8) + ") -> 爆红风险！";
      rep.recommendation = "使用 Y700 免解 BL 内置 AOSP testkey_rsa4096 重签。";
      return rep;
    }
    if (rep.image_info.flags != 0) {
      rep.verdict = PreflightVerdict::DANGER_RED;
      rep.summary = "爆红高危：" + rep.target_partition + " flags=" +
                    std::to_string(rep.image_info.flags) + " 非 0（免解 BL 严禁关闭校验）！";
      rep.recommendation = "重签并将 flags 恢复为 0（Enforcing）。";
      return rep;
    }
    if (rep.target_partition == "vbmeta") {
      // Audit TB322FC SM8750P ABL hard topology constraints:
      // 1) NO chain descriptor may exceed rollback_index_location 3 (ABL slots 0..3 only!)
      // 2) boot (loc=3), recovery (loc=1), vbmeta_system (loc=2) MUST remain Chained (NOT inline Hash!)
      // 3) NO duplicate partition descriptors or duplicate rollback slots!
      std::set<uint32_t> seen_locs;
      std::set<std::string> seen_parts;
      bool has_boot_chain = false;
      bool has_rec_chain = false;
      bool has_vbs_chain = false;
      for (const auto& d : rep.image_info.descriptors) {
        if (d.tag != 2 && d.tag != 4) continue;
        if (!seen_parts.insert(d.partition_name).second) {
          rep.verdict = PreflightVerdict::DANGER_RED;
          rep.summary = "拓扑爆红高危：vbmeta 含重复分区描述符 (" + d.partition_name + ")！";
          rep.recommendation = "请执行「一键修复异常分区」重建干净的 TB322FC vbmeta 拓扑。";
          return rep;
        }
        if (d.tag == 4) {
          if (d.rollback_index_location == 0 || d.rollback_index_location > 3) {
            rep.verdict = PreflightVerdict::DANGER_RED;
            rep.summary = "拓扑爆红高危：非法链式槽位 " + d.partition_name +
                          " (loc=" + std::to_string(d.rollback_index_location) +
                          " 超出 ABL 0~3 上限)！";
            rep.recommendation = "免解 BL 必爆红！必须移除超限链式槽位并改回内联哈希。";
            return rep;
          }
          if (!seen_locs.insert(d.rollback_index_location).second) {
            rep.verdict = PreflightVerdict::DANGER_RED;
            rep.summary = "拓扑爆红高危：链式槽位冲突 (loc=" +
                          std::to_string(d.rollback_index_location) + " 重复)！";
            rep.recommendation = "重建标准 TB322FC 链式槽位（recovery:1, vbmeta_system:2, boot:3）。";
            return rep;
          }
          if (d.partition_name == "boot") {
            if (d.rollback_index_location != 3) {
              rep.verdict = PreflightVerdict::DANGER_RED;
              rep.summary = "拓扑爆红高危：boot 链式槽位异常 (loc=" +
                            std::to_string(d.rollback_index_location) + "，应为 3)！";
              rep.recommendation = "恢复 boot 至标准链式槽位 loc=3。";
              return rep;
            }
            has_boot_chain = true;
          } else if (d.partition_name == "recovery") {
            if (d.rollback_index_location != 1) {
              rep.verdict = PreflightVerdict::DANGER_RED;
              rep.summary = "拓扑爆红高危：recovery 链式槽位异常 (loc=" +
                            std::to_string(d.rollback_index_location) + "，应为 1)！";
              rep.recommendation = "恢复 recovery 至标准链式槽位 loc=1。";
              return rep;
            }
            has_rec_chain = true;
          } else if (d.partition_name == "vbmeta_system") {
            if (d.rollback_index_location != 2) {
              rep.verdict = PreflightVerdict::DANGER_RED;
              rep.summary = "拓扑爆红高危：vbmeta_system 链式槽位异常 (loc=" +
                            std::to_string(d.rollback_index_location) + "，应为 2)！";
              rep.recommendation = "恢复 vbmeta_system 至标准链式槽位 loc=2。";
              return rep;
            }
            has_vbs_chain = true;
          }
        } else if (d.tag == 2) {
          if (d.partition_name == "boot" || d.partition_name == "recovery" ||
              d.partition_name == "vbmeta_system") {
            rep.verdict = PreflightVerdict::DANGER_RED;
            rep.summary = "拓扑爆红高危：vbmeta 将原链式分区 " + d.partition_name +
                          " 误降为非链内联哈希 -> 免解 BL 必爆红！";
            rep.recommendation = "必须将 " + d.partition_name + " 恢复为链式描述符，严禁重启！";
            return rep;
          }
        }
      }
      if (!has_boot_chain || !has_rec_chain || !has_vbs_chain) {
        std::string miss;
        if (!has_boot_chain) miss += " boot(loc=3)";
        if (!has_rec_chain) miss += " recovery(loc=1)";
        if (!has_vbs_chain) miss += " vbmeta_system(loc=2)";
        rep.verdict = PreflightVerdict::DANGER_RED;
        rep.summary = "拓扑爆红高危：vbmeta 缺失必需链式分区:" + miss + "！";
        rep.recommendation = "免解 BL 必爆红！请修复 vbmeta 拓扑后再重启。";
        return rep;
      }
    } else if (rep.target_partition == "vbmeta_system" && !live_vbmeta_path.empty()) {
      // Cross-verify vbmeta_system pubkey against parent vbmeta's chain descriptor (loc=2)!
      rep.live_vbmeta_info = inspect_image(live_vbmeta_path);
      bool matched_chain = false;
      for (const auto& d : rep.live_vbmeta_info.descriptors) {
        if (d.tag == 4 && d.partition_name == "vbmeta_system") {
          matched_chain = (d.public_key_sha1 == rep.image_info.public_key_sha1);
          if (!matched_chain) {
            rep.verdict = PreflightVerdict::DANGER_RED;
            rep.summary = "爆红高危：vbmeta_system 公钥 (" +
                          rep.image_info.public_key_sha1.substr(0, 8) +
                          ") 与主 vbmeta 链(loc=2)不匹配！";
            rep.recommendation = "使用 AOSP testkey 重签 vbmeta_system 并同步主 vbmeta。";
            return rep;
          }
          break;
        }
      }
      if (rep.image_info.rollback_index_location != 0) {
        rep.verdict = PreflightVerdict::DANGER_RED;
        rep.summary = "爆红高危：vbmeta_system 自身 rollback_index_location 非 0！";
        rep.recommendation = "重签 vbmeta_system 修正头部字段。";
        return rep;
      }
    }

    rep.verdict = PreflightVerdict::SAFE_GREEN;
    rep.summary = "拓扑与签名均安全 (AOSP " + rep.image_info.public_key_sha1.substr(0, 8) +
                  " · flags=0 · " + std::to_string(rep.image_info.descriptors.size()) + " 项)";
    rep.recommendation = "Safe to flash.";
    return rep;
  }

  // Binary payload header magic check for child partitions (catches cross-partition misflash!)
  {
    int mfd = open(image_path.c_str(), O_RDONLY);
    if (mfd >= 0) {
      uint8_t mhdr[16] = {};
      ssize_t mn = pread(mfd, mhdr, sizeof(mhdr), 0);
      close(mfd);
      if (mn >= 16) {
        const bool is_and = (std::memcmp(mhdr, "ANDROID!", 8) == 0);
        const bool is_vb = (std::memcmp(mhdr, "VNDRBOOT", 8) == 0);
        const bool is_dt = (mhdr[0] == 0xD7 && mhdr[1] == 0xB7 && mhdr[2] == 0xAB && mhdr[3] == 0x1E) ||
                           (mhdr[0] == 0xD0 && mhdr[1] == 0x0D && mhdr[2] == 0xFE && mhdr[3] == 0xED);
        const uint32_t ksz = static_cast<uint32_t>(mhdr[8]) |
                             (static_cast<uint32_t>(mhdr[9]) << 8) |
                             (static_cast<uint32_t>(mhdr[10]) << 16) |
                             (static_cast<uint32_t>(mhdr[11]) << 24);
        if (rep.target_partition == "boot" && (!is_and || ksz == 0)) {
          rep.verdict = PreflightVerdict::DANGER_RED;
          rep.summary = "严重异常：boot 分区缺少有效内核头 (ANDROID! / kernel_size=0) -> 必不开机！";
          rep.recommendation = "疑似跨分区错刷（如将 init_boot 刷入 boot），请立即恢复正确 boot 镜像！";
          return rep;
        }
        if ((rep.target_partition == "init_boot" || rep.target_partition == "recovery") &&
            (!is_and || ksz > 0)) {
          rep.verdict = PreflightVerdict::DANGER_RED;
          rep.summary = "严重异常：" + rep.target_partition +
                        " 分区文件头异常（疑似刷错镜像或含独立内核）！";
          rep.recommendation = "请重新刷入正确的 " + rep.target_partition + " 镜像。";
          return rep;
        }
        if (rep.target_partition == "vendor_boot" && !is_vb) {
          rep.verdict = PreflightVerdict::DANGER_RED;
          rep.summary = "严重异常：vendor_boot 缺少 VNDRBOOT 文件头！";
          rep.recommendation = "请恢复正确的 vendor_boot 镜像。";
          return rep;
        }
        if (rep.target_partition == "dtbo" && !is_dt) {
          rep.verdict = PreflightVerdict::DANGER_RED;
          rep.summary = "严重异常：dtbo 缺少 DTBO/FDT 文件头！";
          rep.recommendation = "请恢复正确的 dtbo 镜像。";
          return rep;
        }
      }
    }
  }

  // Inspect live vbmeta (if supplied) to determine whether partition is Chained or Inline-Hashed!
  const DescriptorInfo* live_chain = nullptr;
  const DescriptorInfo* live_hash = nullptr;
  if (!live_vbmeta_path.empty()) {
    rep.live_vbmeta_info = inspect_image(live_vbmeta_path);
    if (rep.live_vbmeta_info.has_avb) {
      rep.vbmeta_flags_disabled = (rep.live_vbmeta_info.flags != 0);
      for (const auto& d : rep.live_vbmeta_info.descriptors) {
        if (d.tag == 4 && d.partition_name == rep.target_partition) {
          rep.vbmeta_has_chain = true;
          live_chain = &d;
        } else if (d.tag == 2 && d.partition_name == rep.target_partition) {
          rep.vbmeta_has_inline_hash = true;
          live_hash = &d;
        }
      }
    }
  } else {
    // Fallback to known Y700 Gen 4 stock topology when running offline without vbmeta.
    if (rep.target_partition == "boot" || rep.target_partition == "recovery") {
      rep.vbmeta_has_chain = true;
    } else if (rep.target_partition == "init_boot" || rep.target_partition == "vendor_boot" ||
               rep.target_partition == "dtbo") {
      rep.vbmeta_has_inline_hash = true;
    }
  }

  // Hard TB322FC Topology Sanity Check: NEVER report SAFE_GREEN if vbmeta itself has a Red-State
  // topology for this partition (e.g. boot/recovery downgraded to inline hash, or init_boot/dtbo/
  // vendor_boot promoted to chain loc > 3, or vbmeta flags != 0)!
  if (rep.vbmeta_flags_disabled) {
    rep.verdict = PreflightVerdict::DANGER_RED;
    rep.summary = "爆红高危：当前主 vbmeta flags=" +
                  std::to_string(rep.live_vbmeta_info.flags) + " 非 0！";
    rep.recommendation = "免解 BL 严禁非 0 flags，请修复主 vbmeta。";
    return rep;
  }
  if (rep.target_partition == "boot" || rep.target_partition == "recovery") {
    const uint32_t exp_loc = (rep.target_partition == "boot") ? 3 : 1;
    if (rep.vbmeta_has_inline_hash || !rep.vbmeta_has_chain) {
      rep.verdict = PreflightVerdict::DANGER_RED;
      rep.summary = "拓扑爆红高危：" + rep.target_partition +
                    " 在主 vbmeta 中被误降为非链或缺失（原厂要求链式 loc=" +
                    std::to_string(exp_loc) + "）！";
      rep.recommendation = "严禁重启！请使用「一键修复异常分区」恢复标准链式拓扑。";
      return rep;
    }
    if (live_chain != nullptr && live_chain->rollback_index_location != exp_loc) {
      rep.verdict = PreflightVerdict::DANGER_RED;
      rep.summary = "拓扑爆红高危：" + rep.target_partition + " 链式槽位异常 (loc=" +
                    std::to_string(live_chain->rollback_index_location) + "，应为 " +
                    std::to_string(exp_loc) + ")！";
      rep.recommendation = "请恢复标准链式槽位后再重启。";
      return rep;
    }
  } else if (rep.target_partition == "init_boot" || rep.target_partition == "vendor_boot" ||
             rep.target_partition == "dtbo") {
    if (rep.vbmeta_has_chain) {
      const uint32_t got_loc = live_chain ? live_chain->rollback_index_location : 0;
      rep.verdict = PreflightVerdict::DANGER_RED;
      rep.summary = "拓扑爆红高危：" + rep.target_partition + " 被强改链式 (loc=" +
                    std::to_string(got_loc) + ")，超出 Y700 ABL 槽位上限必爆红！";
      rep.recommendation = "严禁重启！必须将其恢复为非链内联哈希并同步主 vbmeta。";
      return rep;
    }
    if (!rep.vbmeta_has_inline_hash && rep.live_vbmeta_info.has_avb) {
      rep.verdict = PreflightVerdict::NEEDS_SIGN_NONCHAINED;
      rep.summary = rep.target_partition == "init_boot"
                        ? "主 vbmeta 未包含 init_boot（可能是 A17/358 vbmeta_system 布局，或描述符缺失）"
                        : ("拓扑异常：主 vbmeta 缺失 " + rep.target_partition + " 内联哈希描述符！");
      rep.recommendation = "请确认是否需要 A17/358 迁移，或通过非链签名同步写入 vbmeta。";
      return rep;
    }
  }

  // Anti-rollback check against live partition (if provided).
  if (!live_partition_path.empty()) {
    ImageAvbInfo live_p = inspect_image(live_partition_path);
    if (live_p.has_avb && rep.image_info.has_avb &&
        rep.image_info.rollback_index < live_p.rollback_index) {
      rep.rollback_ok = false;
    }
  }

  if (rep.vbmeta_has_chain) {
    bool key_ok = rep.image_info.is_aosp_testkey;
    if (live_chain && !live_chain->public_key_sha1.empty()) {
      key_ok = (rep.image_info.public_key_sha1 == live_chain->public_key_sha1);
    }
    if (rep.image_info.has_avb && rep.image_info.is_footer && rep.image_info.is_signed &&
        rep.image_info.sig_verified && rep.image_info.payload_hash_verified && key_ok &&
        rep.image_info.flags == 0 && rep.rollback_ok) {
      rep.verdict = PreflightVerdict::SAFE_GREEN;
      rep.summary = "Chained AVB PASS (" + rep.image_info.algorithm_name + ", key " +
                    rep.image_info.public_key_sha1.substr(0, 8) + ")";
      rep.recommendation = "Safe to flash directly on locked BL.";
    } else {
      rep.verdict = PreflightVerdict::NEEDS_SIGN_CHAINED;
      if (!rep.image_info.has_avb) {
        rep.summary = "UNSIGNED image for chained partition '" + rep.target_partition +
                      "' -> RED STATE RISK!";
      } else if (!rep.image_info.payload_hash_verified) {
        rep.summary = "AVB payload hash MISMATCH (tampered/un-resigned) -> RED STATE RISK!";
      } else if (!rep.image_info.sig_verified) {
        rep.summary = "AVB RSA signature INVALID -> RED STATE RISK!";
      } else if (!key_ok) {
        rep.summary = "AVB key mismatch (got " + rep.image_info.public_key_sha1.substr(0, 8) +
                      ", need Y700 testkey 2597c218) -> RED STATE RISK!";
      } else if (!rep.rollback_ok) {
        rep.summary = "AVB rollback index lower than active slot -> RED STATE RISK!";
      } else {
        rep.summary = "AVB flags/footer mismatch -> RED STATE RISK!";
      }
      rep.recommendation = "Enable Auto-Sign (Chained) to sign with Y700 AOSP testkey_rsa4096.";
    }
    return rep;
  }

  if (rep.vbmeta_has_inline_hash) {
    // Check whether image matches live vbmeta's inline hash descriptor!
    bool digest_matches_vbmeta = false;
    if (live_hash && rep.image_info.has_avb && rep.image_info.is_footer &&
        rep.image_info.payload_hash_verified && rep.image_info.sig_verified &&
        rep.image_info.is_aosp_testkey) {
      for (const auto& d : rep.image_info.descriptors) {
        if (d.tag == 2 && d.partition_name == rep.target_partition &&
            d.digest == live_hash->digest && d.image_size == live_hash->image_size) {
          digest_matches_vbmeta = true;
          break;
        }
      }
    }
    if (digest_matches_vbmeta) {
      rep.verdict = PreflightVerdict::SAFE_GREEN;
      rep.summary = "Inline AVB PASS (matches active vbmeta hash & AOSP testkey)";
      rep.recommendation = "Safe to flash directly.";
    } else {
      rep.verdict = PreflightVerdict::NEEDS_SIGN_NONCHAINED;
      if (!rep.image_info.has_avb) {
        rep.summary = "UNSIGNED image for vbmeta-hashed '" + rep.target_partition +
                      "' -> RED STATE RISK!";
      } else if (!rep.image_info.payload_hash_verified || !rep.image_info.sig_verified) {
        rep.summary = "Broken AVB footer on '" + rep.target_partition + "' -> RED STATE RISK!";
      } else {
        rep.summary = "Modified '" + rep.target_partition +
                      "' differs from active vbmeta inline hash -> RED STATE RISK!";
      }
      rep.recommendation =
          "Auto-Sign (Non-Chained: sync vbmeta hash) OR Promote to Chained in vbmeta.";
    }
    return rep;
  }

  // Non-protected partition.
  rep.verdict = PreflightVerdict::SAFE_GREEN;
  rep.summary = "Partition '" + rep.target_partition + "' is not AVB-checked by vbmeta.";
  rep.recommendation = "Safe to flash.";
  return rep;
}

SignResult sign_image(const std::string& src_path, const std::string& dst_path,
                      const SignOptions& opts) {
  SignResult res;
  std::string part = normalize_partition_name(opts.partition_name);
  if (part.empty()) {
    res.message = "partition_name is required";
    return res;
  }

  std::string err;
  UniquePkey pkey = load_private_key(opts.key_pem_path, &err);
  if (!pkey) {
    res.message = err;
    return res;
  }

  std::vector<uint8_t> pubkey;
  uint32_t key_bits = 0;
  if (!encode_avb_pubkey(pkey.get(), &pubkey, &key_bits, &err)) {
    res.message = err;
    return res;
  }
  uint32_t alg_id = alg_for_key_bits(key_bits, false);
  res.public_key_sha1 = sha1_hex(pubkey.data(), pubkey.size());

  ImageAvbInfo src_info = inspect_image(src_path);
  if (!src_info.valid_file) {
    res.message = "Cannot read source image: " + src_info.error;
    return res;
  }
  ImageAvbInfo ref_info;
  if (!opts.ref_image_path.empty()) ref_info = inspect_image(opts.ref_image_path);

  uint64_t part_size = opts.partition_size;
  if (part_size == 0 && ref_info.valid_file && ref_info.file_size > 0 &&
      ref_info.file_size % kBlockSize == 0) {
    part_size = ref_info.file_size;
  }
  if (part_size == 0) part_size = default_y700_partition_size(part);
  if (part_size == 0 && src_info.is_footer && src_info.file_size % kBlockSize == 0) {
    part_size = src_info.file_size;
  }
  if (part_size == 0 || part_size % kBlockSize != 0) {
    res.message = "Invalid partition_size (" + std::to_string(part_size) + ") for " + part;
    return res;
  }

  // Extract metadata to preserve (salt, props, rollback_index) from source or reference live partition.
  std::vector<uint8_t> salt;
  std::vector<std::vector<uint8_t>> props_raw;
  uint64_t rollback = 0;
  std::string hash_alg = "sha256";

  auto harvest_meta = [&](const ImageAvbInfo& info) {
    if (!info.has_avb) return;
    rollback = std::max(rollback, info.rollback_index);
    for (const auto& d : info.descriptors) {
      if (d.tag == 2 && salt.empty() && !d.salt.empty()) {
        salt = d.salt;
        if (!d.hash_algorithm.empty()) hash_alg = d.hash_algorithm;
      } else if (d.tag == 0 && opts.keep_existing_props && props_raw.empty()) {
        props_raw.push_back(d.raw);
      }
    }
  };
  harvest_meta(src_info);
  if (ref_info.has_avb) {
    rollback = std::max(rollback, ref_info.rollback_index);
    if (opts.rollback_index_override >= 0) {
    rollback = static_cast<uint64_t>(opts.rollback_index_override);
  }
  if (salt.empty()) {
      for (const auto& d : ref_info.descriptors) {
        if (d.tag == 2 && !d.salt.empty()) {
          salt = d.salt;
          if (!d.hash_algorithm.empty()) hash_alg = d.hash_algorithm;
          break;
        }
      }
    }
    if (opts.keep_existing_props && props_raw.empty()) {
      for (const auto& d : ref_info.descriptors) {
        if (d.tag == 0) props_raw.push_back(d.raw);
      }
    }
  }
  if (opts.rollback_index_override >= 0) {
    rollback = static_cast<uint64_t>(opts.rollback_index_override);
  }
  if (salt.empty()) {
    salt.resize(32);
    RAND_bytes(salt.data(), static_cast<int>(salt.size()));
  }

  uint64_t payload_size = src_info.is_footer ? src_info.original_image_size : src_info.file_size;
  uint64_t vbmeta_off = round_up(payload_size, kBlockSize);
  if (vbmeta_off + 2 * kBlockSize > part_size) {
    res.message = "Payload too large for partition_size";
    return res;
  }

  // Stream copy clean payload [0..payload_size) to temporary file and hash on the fly.
  int in_fd = open(src_path.c_str(), O_RDONLY);
  if (in_fd < 0) {
    res.message = "Failed to open source for reading";
    return res;
  }

  std::string tmp_dst = dst_path + ".gugu_tmp";
  int out_fd = open(tmp_dst.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
  if (out_fd < 0) {
    close(in_fd);
    res.message = "Failed to create output file: " + tmp_dst;
    return res;
  }

  const EVP_MD* md = (hash_alg == "sha512") ? EVP_sha512() : EVP_sha256();
  UniqueMdCtx mctx(EVP_MD_CTX_new());
  if (!mctx || !EVP_DigestInit_ex(mctx.get(), md, nullptr) ||
      (!salt.empty() && !EVP_DigestUpdate(mctx.get(), salt.data(), salt.size()))) {
    close(in_fd);
    close(out_fd);
    unlink(tmp_dst.c_str());
    res.message = "Digest init failed";
    return res;
  }

  std::vector<uint8_t> buf(kStreamChunk);
  uint64_t left = payload_size;
  uint64_t pos = 0;
  while (left > 0) {
    size_t want = static_cast<size_t>(std::min<uint64_t>(buf.size(), left));
    if (!pread_exact(in_fd, pos, buf.data(), want) ||
        !EVP_DigestUpdate(mctx.get(), buf.data(), want) || !write_all(out_fd, buf.data(), want)) {
      close(in_fd);
      close(out_fd);
      unlink(tmp_dst.c_str());
      res.message = "I/O error while streaming payload";
      return res;
    }
    pos += want;
    left -= want;
  }
  close(in_fd);

  uint8_t digest_raw[EVP_MAX_MD_SIZE];
  unsigned int digest_len = 0;
  EVP_DigestFinal_ex(mctx.get(), digest_raw, &digest_len);
  std::vector<uint8_t> digest(digest_raw, digest_raw + digest_len);

  std::vector<uint8_t> hash_desc =
      encode_hash_descriptor(part, payload_size, hash_alg, salt, digest, 0);
  std::vector<std::vector<uint8_t>> child_descs;
  child_descs.push_back(hash_desc);
  for (const auto& p : props_raw) child_descs.push_back(p);

  std::vector<uint8_t> child_vbmeta;
  if (!build_vbmeta_blob(child_descs, pkey.get(), alg_id, rollback, 0 /*flags*/,
                         0 /*rollback_index_location*/, 0 /*minor*/, &child_vbmeta, nullptr,
                         &err)) {
    close(out_fd);
    unlink(tmp_dst.c_str());
    res.message = err;
    return res;
  }

  uint64_t vbmeta_padded = round_up(child_vbmeta.size(), kBlockSize);
  if (vbmeta_off + vbmeta_padded + kBlockSize > part_size) {
    close(out_fd);
    unlink(tmp_dst.c_str());
    res.message = "Signed vbmeta + footer does not fit in partition_size";
    return res;
  }
  uint64_t tail_zeros = part_size - vbmeta_off - vbmeta_padded - kBlockSize;
  std::vector<uint8_t> footer = encode_footer(payload_size, vbmeta_off, child_vbmeta.size());

  bool io_ok = write_zeros(out_fd, vbmeta_off - payload_size) &&
               write_all(out_fd, child_vbmeta.data(), child_vbmeta.size()) &&
               write_zeros(out_fd, vbmeta_padded - child_vbmeta.size()) &&
               write_zeros(out_fd, tail_zeros) && write_zeros(out_fd, kBlockSize - kFooterSize) &&
               write_all(out_fd, footer.data(), footer.size()) && (fsync(out_fd) == 0);
  close(out_fd);
  if (!io_ok) {
    unlink(tmp_dst.c_str());
    res.message = "Failed writing AVB footer";
    return res;
  }
  if (rename(tmp_dst.c_str(), dst_path.c_str()) != 0) {
    unlink(tmp_dst.c_str());
    res.message = "Failed renaming signed output into place";
    return res;
  }

  // Self-verify output image immediately!
  ImageAvbInfo chk = inspect_image(dst_path);
  if (!chk.has_avb || !chk.sig_verified || !chk.payload_hash_verified) {
    res.message = "Internal self-verification failed after signing!";
    return res;
  }

  res.original_image_size = payload_size;
  res.signed_image_size = part_size;
  res.rollback_index = rollback;

  // Optionally rebuild vbmeta to match Chained or Non-Chained mode!
  if (!opts.vbmeta_in_path.empty() && !opts.vbmeta_out_path.empty()) {
    ImageAvbInfo vbm = inspect_image(opts.vbmeta_in_path);
    if (!vbm.has_avb || vbm.is_footer) {
      res.message = "Invalid input vbmeta: " + opts.vbmeta_in_path;
      return res;
    }

    uint32_t used_locs_max = 0;
    uint32_t existing_chain_loc = 0;
    bool had_chain_desc = false;
    bool had_hash_desc = false;
    std::set<uint32_t> used_locs;
    for (const auto& d : vbm.descriptors) {
      if (d.tag == 4) {
        used_locs.insert(d.rollback_index_location);
        used_locs_max = std::max(used_locs_max, d.rollback_index_location);
        if (d.partition_name == part) {
          existing_chain_loc = d.rollback_index_location;
          had_chain_desc = true;
        }
      } else if (d.tag == 2 && d.partition_name == part) {
        had_hash_desc = true;
      }
    }

    // Hard TB322FC Locked-BL Red-State Protection:
    // 1) Never downgrade an existing chained partition (boot loc=3 / recovery loc=1 / vbmeta_system loc=2)
    //    into an inline Hash descriptor inside vbmeta — breaks ABL rollback slot topology!
    // 2) Never allocate a brand-new ChainPartitionDescriptor at rollback_index_location > 3
    //    (e.g. turning init_boot / vendor_boot / dtbo into loc=4/5/6) — overflows QCOM SM8750 ABL
    //    rollback slots (0..3) and triggers immediate Red State!
    if (!opts.allow_unsafe_topology_change) {
      if (had_chain_desc && opts.mode == SignMode::NON_CHAINED) {
        res.message = "安全拦截：" + part + " 在当前 vbmeta 中是链式分区 (loc=" +
                      std::to_string(existing_chain_loc) +
                      ")，严禁改为非链式（免解 BL 必爆红）！请改用「AOSP 标准」或「链式签名」";
        return res;
      }
      if (!had_chain_desc && opts.mode == SignMode::CHAINED) {
        uint32_t next_loc = std::max<uint32_t>(1, used_locs_max + 1);
        while (used_locs.count(next_loc)) ++next_loc;
        if (next_loc > 3 || had_hash_desc) {
          res.message = "安全拦截：" + part +
                        " 在当前 vbmeta 中为内联哈希分区，且 Y700 四代 ABL 仅支持 0~3 号链式回滚槽位（已占满 1=recovery, 2=vbmeta_system, 3=boot），新增 loc=" +
                        std::to_string(next_loc) +
                        " 会导致免解 BL 必爆红！请改用「非链签名」或「AOSP 标准」";
          return res;
        }
      }
    }

    std::vector<std::vector<uint8_t>> new_descs;
    bool inserted = false;
    uint32_t chosen_loc = existing_chain_loc;
    if (opts.mode == SignMode::CHAINED && chosen_loc == 0) {
      chosen_loc = std::max<uint32_t>(1, used_locs_max + 1);
      while (used_locs.count(chosen_loc)) ++chosen_loc;
    }

    for (const auto& d : vbm.descriptors) {
      if ((d.tag == 2 || d.tag == 4) && d.partition_name == part) {
        if (!inserted) {
          if (opts.mode == SignMode::CHAINED) {
            new_descs.push_back(encode_chain_descriptor(part, chosen_loc, pubkey, 0));
          } else {
            new_descs.push_back(hash_desc);
          }
          inserted = true;
        }
        continue;
      }
      // Keep all other descriptors; if a CHAIN descriptor exists for another partition, preserve it
      // (with its existing pubkey — on Y700 all chains already use AOSP testkey_rsa4096!).
      new_descs.push_back(d.raw);
    }
    if (!inserted) {
      if (opts.mode == SignMode::CHAINED) {
        new_descs.push_back(encode_chain_descriptor(part, chosen_loc, pubkey, 0));
      } else {
        new_descs.push_back(hash_desc);
      }
    }

    uint32_t new_flags = opts.flags_override >= 0 ? static_cast<uint32_t>(opts.flags_override)
                                                  : vbm.flags;
    std::vector<uint8_t> vbm_blob;
    if (!build_vbmeta_blob(new_descs, pkey.get(), alg_id, vbm.rollback_index, new_flags,
                           vbm.rollback_index_location, 0, &vbm_blob, nullptr, &err)) {
      res.message = "Failed rebuilding vbmeta: " + err;
      return res;
    }

    uint64_t vbm_part_sz = std::max<uint64_t>(vbm.file_size, 65536ULL);
    if (vbm_blob.size() > vbm_part_sz) {
      res.message = "Rebuilt vbmeta exceeds 64 KiB partition";
      return res;
    }
    std::string tmp_vbm = opts.vbmeta_out_path + ".gugu_tmp";
    int vfd = open(tmp_vbm.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (vfd < 0) {
      res.message = "Cannot create vbmeta output: " + tmp_vbm;
      return res;
    }
    bool vok = write_all(vfd, vbm_blob.data(), vbm_blob.size()) &&
               write_zeros(vfd, vbm_part_sz - vbm_blob.size()) && (fsync(vfd) == 0);
    close(vfd);
    if (!vok || rename(tmp_vbm.c_str(), opts.vbmeta_out_path.c_str()) != 0) {
      unlink(tmp_vbm.c_str());
      res.message = "Failed writing rebuilt vbmeta";
      return res;
    }

    std::string pc_detail;
    if (!verify_parent_child(opts.vbmeta_out_path, dst_path, part, &pc_detail)) {
      res.message = "Parent-child AVB verification failed: " + pc_detail;
      return res;
    }
    res.vbmeta_updated = true;
    res.chain_rollback_location = (opts.mode == SignMode::CHAINED) ? chosen_loc : 0;
  }

  res.ok = true;
  res.message = std::string(opts.mode == SignMode::CHAINED ? "Chained" : "Non-chained") +
                " AVB sign OK (" + part + ", key=" + res.public_key_sha1.substr(0, 8) +
                (res.vbmeta_updated ? ", vbmeta synced)" : ")");
  return res;
}

SignResult resign_vbmeta(const std::string& vbmeta_in, const std::string& vbmeta_out,
                         const std::string& key_pem_path, int flags_override,
                         int64_t rollback_index_override) {
  SignResult res;
  ImageAvbInfo vbm = inspect_image(vbmeta_in);
  if (!vbm.has_avb || vbm.is_footer) {
    res.message = "Invalid standalone vbmeta input";
    return res;
  }
  std::string err;
  UniquePkey pkey = load_private_key(key_pem_path, &err);
  if (!pkey) {
    res.message = err;
    return res;
  }
  std::vector<uint8_t> pubkey;
  uint32_t key_bits = 0;
  if (!encode_avb_pubkey(pkey.get(), &pubkey, &key_bits, &err)) {
    res.message = err;
    return res;
  }
  uint32_t alg_id = alg_for_key_bits(key_bits, false);
  res.public_key_sha1 = sha1_hex(pubkey.data(), pubkey.size());

  std::vector<std::vector<uint8_t>> descs;
  for (const auto& d : vbm.descriptors) {
    if (d.tag == 4) {
      descs.push_back(encode_chain_descriptor(d.partition_name, d.rollback_index_location, pubkey,
                                              d.flags));
    } else {
      descs.push_back(d.raw);
    }
  }
  uint32_t flags = flags_override >= 0 ? static_cast<uint32_t>(flags_override) : vbm.flags;
  uint64_t rb = rollback_index_override >= 0 ? static_cast<uint64_t>(rollback_index_override)
                                             : vbm.rollback_index;
  std::vector<uint8_t> blob;
  if (!build_vbmeta_blob(descs, pkey.get(), alg_id, rb, flags,
                         vbm.rollback_index_location, 0, &blob, nullptr, &err)) {
    res.message = err;
    return res;
  }
  uint64_t out_sz = std::max<uint64_t>(vbm.file_size, 65536ULL);
  std::string tmp = vbmeta_out + ".gugu_tmp";
  int fd = open(tmp.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
  if (fd < 0) {
    res.message = "Cannot create vbmeta output";
    return res;
  }
  bool ok = write_all(fd, blob.data(), blob.size()) && write_zeros(fd, out_sz - blob.size()) &&
            (fsync(fd) == 0);
  close(fd);
  if (!ok || rename(tmp.c_str(), vbmeta_out.c_str()) != 0) {
    unlink(tmp.c_str());
    res.message = "Failed writing vbmeta";
    return res;
  }
  ImageAvbInfo chk = inspect_image(vbmeta_out);
  if (!chk.has_avb || !chk.sig_verified) {
    res.message = "Re-signed vbmeta failed self-verify";
    return res;
  }
  res.ok = true;
  res.vbmeta_updated = true;
  res.signed_image_size = out_sz;
  res.message = "vbmeta re-signed OK (key=" + res.public_key_sha1.substr(0, 8) +
                ", flags=" + std::to_string(flags) + ")";
  return res;
}

bool verify_parent_child(const std::string& vbmeta_path, const std::string& child_path,
                         const std::string& partition_name, std::string* detail_out) {
  std::string part = normalize_partition_name(partition_name);
  ImageAvbInfo parent = inspect_image(vbmeta_path);
  ImageAvbInfo child = inspect_image(child_path);
  if (!parent.has_avb || parent.is_footer || !parent.sig_verified) {
    if (detail_out) *detail_out = "Parent vbmeta invalid or bad signature";
    return false;
  }
  if (!child.has_avb || !child.is_footer || !child.sig_verified || !child.payload_hash_verified) {
    if (detail_out) *detail_out = "Child partition AVB footer/signature/hash invalid";
    return false;
  }

  for (const auto& d : parent.descriptors) {
    if (d.tag == 4 && d.partition_name == part) {
      if (child.public_key_sha1 != d.public_key_sha1) {
        if (detail_out) *detail_out = "Chained public key mismatch";
        return false;
      }
      if (child.flags != 0 || child.rollback_index_location != 0) {
        if (detail_out) *detail_out = "Chained child flags/rollback_index_location non-zero";
        return false;
      }
      if (detail_out) *detail_out = "CHAINED OK (loc=" + std::to_string(d.rollback_index_location) +
                                    ", key=" + d.public_key_sha1.substr(0, 8) + ")";
      return true;
    }
    if (d.tag == 2 && d.partition_name == part) {
      for (const auto& cd : child.descriptors) {
        if (cd.tag == 2 && cd.partition_name == part && cd.digest == d.digest &&
            cd.image_size == d.image_size) {
          if (detail_out) *detail_out = "NON-CHAINED INLINE HASH OK";
          return true;
        }
      }
      if (detail_out) *detail_out = "Parent inline hash differs from child digest";
      return false;
    }
  }
  if (detail_out) *detail_out = "Partition '" + part + "' not referenced in parent vbmeta";
  return false;
}

std::vector<PartitionHealth> scan_device_avb(const std::string& slot_suffix,
                                             const std::string& block_dir) {
  static const char* kParts[] = {"vbmeta",     "boot", "init_boot", "vendor_boot",
                                 "dtbo",       "recovery", "vbmeta_system"};
  std::string vbmeta_dev = block_dir + "/vbmeta" + slot_suffix;
  if (access(vbmeta_dev.c_str(), R_OK) != 0) vbmeta_dev = block_dir + "/vbmeta";

  std::vector<PartitionHealth> list;
  for (const char* name : kParts) {
    PartitionHealth h;
    h.partition_name = name;
    std::string dev = block_dir + "/" + name + slot_suffix;
    if (access(dev.c_str(), R_OK) != 0) dev = block_dir + "/" + name;
    h.device_path = dev;
    if (access(dev.c_str(), R_OK) != 0) {
      h.present = false;
      h.verdict = PreflightVerdict::DANGER_RED;
      h.status_text = "Not accessible";
      list.push_back(std::move(h));
      continue;
    }
    h.present = true;
    PreflightReport rep = preflight_check(dev, name, vbmeta_dev, "");
    h.verdict = rep.verdict;
    h.info = std::move(rep.image_info);
    h.status_text = rep.summary;
    list.push_back(std::move(h));
  }
  return list;
}

namespace {

std::string format_rollback_date(uint64_t rb) {
  if (rb == 0) return "0 (无限制)";
  if (rb < 1000000000ULL) return "index=" + std::to_string(rb);
  time_t t = static_cast<time_t>(rb);
  struct tm utc {};
  if (gmtime_r(&t, &utc) == nullptr) return std::to_string(rb);
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", utc.tm_year + 1900, utc.tm_mon + 1,
                utc.tm_mday);
  return std::string(buf);
}

std::string sha256_file_hex(const std::string& path, uint64_t* size_out, bool* is_elf_out) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return "";
  uint64_t sz = query_file_or_block_size(fd);
  if (size_out) *size_out = sz;
  UniqueMdCtx ctx(EVP_MD_CTX_new());
  if (!ctx || !EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr)) {
    close(fd);
    return "";
  }
  std::vector<uint8_t> buf(kStreamChunk);
  uint64_t left = sz;
  uint64_t pos = 0;
  bool first = true;
  while (left > 0) {
    size_t want = static_cast<size_t>(std::min<uint64_t>(buf.size(), left));
    if (!pread_exact(fd, pos, buf.data(), want)) break;
    if (first && want >= 4 && is_elf_out) {
      *is_elf_out = (buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F');
    }
    first = false;
    EVP_DigestUpdate(ctx.get(), buf.data(), want);
    pos += want;
    left -= want;
  }
  close(fd);
  if (left != 0) return "";
  uint8_t digest[32];
  unsigned int dlen = 0;
  EVP_DigestFinal_ex(ctx.get(), digest, &dlen);
  static const char kHex[] = "0123456789abcdef";
  std::string hex;
  hex.reserve(64);
  for (unsigned int i = 0; i < dlen; ++i) {
    hex.push_back(kHex[(digest[i] >> 4) & 0xF]);
    hex.push_back(kHex[digest[i] & 0xF]);
  }
  return hex;
}

}  // namespace

AblStatus inspect_abl(const std::string& abl_path) {
  AblStatus st;
  if (access(abl_path.c_str(), R_OK) != 0) {
    st.summary = "未检测到 abl 分区";
    return st;
  }
  st.present = true;
  st.sha256 = sha256_file_hex(abl_path, &st.size, &st.is_elf);
  if (st.sha256.empty()) {
    st.summary = "读取 abl 失败";
    return st;
  }
  st.is_legacy_aosp_compatible = (st.sha256 == kY700LegacyAblSha256);
  if (st.is_legacy_aosp_compatible) {
    st.summary = "兼容旧版 ABL（支持免解 BL AOSP testkey 签名）";
  } else {
    st.summary = "检测到非旧版 ABL（可能是 ZUX A17 / A16-358 新版 ABL）：AOSP 签名可能受限，建议先刷回旧版兼容 ABL 并迁移 vbmeta_system 中的 init_boot";
  }
  return st;
}

bool vbmeta_system_owns_init_boot(const std::string& vbmeta_system_path) {
  ImageAvbInfo info = inspect_image(vbmeta_system_path);
  if (!info.has_avb || info.is_footer) return false;
  for (const auto& d : info.descriptors) {
    if ((d.tag == 2 || d.tag == 4) && d.partition_name == "init_boot") return true;
    if (d.tag == 0 && d.prop_key.find("init_boot") != std::string::npos) return true;
  }
  return false;
}

MigrateResult migrate_init_boot_from_vbmeta_system(const std::string& vbmeta_system_in,
                                                   const std::string& vbmeta_system_out,
                                                   const std::string& vbmeta_in,
                                                   const std::string& vbmeta_out,
                                                   const std::string& init_boot_path,
                                                   const std::string& key_pem_path) {
  MigrateResult mr;
  ImageAvbInfo vbs = inspect_image(vbmeta_system_in);
  ImageAvbInfo vbm = inspect_image(vbmeta_in);
  ImageAvbInfo ib = inspect_image(init_boot_path);

  if (!vbs.has_avb || vbs.is_footer) {
    mr.message = "Invalid vbmeta_system input: " + vbmeta_system_in;
    return mr;
  }
  if (!vbm.has_avb || vbm.is_footer) {
    mr.message = "Invalid vbmeta input: " + vbmeta_in;
    return mr;
  }
  if (!ib.valid_file) {
    mr.message = "Invalid init_boot input: " + init_boot_path;
    return mr;
  }

  std::string err;
  UniquePkey pkey = load_private_key(key_pem_path, &err);
  if (!pkey) {
    mr.message = err;
    return mr;
  }
  std::vector<uint8_t> pubkey;
  uint32_t key_bits = 0;
  if (!encode_avb_pubkey(pkey.get(), &pubkey, &key_bits, &err)) {
    mr.message = err;
    return mr;
  }
  uint32_t alg_id = alg_for_key_bits(key_bits, false);

  // 1) Strip any init_boot hash/chain/prop descriptors from vbmeta_system!
  std::vector<std::vector<uint8_t>> clean_vbs_descs;
  std::vector<std::vector<uint8_t>> migrated_ib_props;
  for (const auto& d : vbs.descriptors) {
    if ((d.tag == 2 || d.tag == 4) && d.partition_name == "init_boot") {
      mr.vbmeta_system_had_init_boot = true;
      continue;
    }
    if (d.tag == 0 && d.prop_key.find("init_boot") != std::string::npos) {
      mr.vbmeta_system_had_init_boot = true;
      migrated_ib_props.push_back(d.raw);
      continue;
    }
    clean_vbs_descs.push_back(d.raw);
  }

  // Re-sign vbmeta_system preserving its rollback_index (e.g., 1788566400) & pvmfw/system props!
  std::vector<uint8_t> vbs_blob;
  if (!build_vbmeta_blob(clean_vbs_descs, pkey.get(), alg_id, vbs.rollback_index, vbs.flags,
                         vbs.rollback_index_location, 0, &vbs_blob, nullptr, &err)) {
    mr.message = "Failed rebuilding vbmeta_system: " + err;
    return mr;
  }
  uint64_t vbs_sz = std::max<uint64_t>(vbs.file_size, 65536ULL);
  std::string tmp_vbs = vbmeta_system_out + ".gugu_tmp";
  int sfd = open(tmp_vbs.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
  if (sfd < 0) {
    mr.message = "Cannot create vbmeta_system output";
    return mr;
  }
  bool sok = write_all(sfd, vbs_blob.data(), vbs_blob.size()) &&
             write_zeros(sfd, vbs_sz - vbs_blob.size()) && (fsync(sfd) == 0);
  close(sfd);
  if (!sok || rename(tmp_vbs.c_str(), vbmeta_system_out.c_str()) != 0) {
    unlink(tmp_vbs.c_str());
    mr.message = "Failed writing migrated vbmeta_system";
    return mr;
  }
  mr.vbmeta_system_updated = true;

  // 2) Harvest init_boot's Hash descriptor (from init_boot footer, or compute fresh if unsigned).
  std::vector<uint8_t> ib_hash_desc;
  for (const auto& d : ib.descriptors) {
    if (d.tag == 2 && d.partition_name == "init_boot") {
      ib_hash_desc = d.raw;
    } else if (d.tag == 0 && d.prop_key.find("init_boot") != std::string::npos &&
               migrated_ib_props.empty()) {
      migrated_ib_props.push_back(d.raw);
    }
  }
  if (ib_hash_desc.empty()) {
    // Compute fresh SHA256 hash descriptor directly on init_boot payload.
    std::vector<uint8_t> salt(32);
    RAND_bytes(salt.data(), 32);
    int ifd = open(init_boot_path.c_str(), O_RDONLY);
    if (ifd < 0) {
      mr.message = "Cannot read init_boot";
      return mr;
    }
    uint64_t payload = ib.is_footer ? ib.original_image_size : ib.file_size;
    std::vector<uint8_t> dig;
    bool dok = compute_stream_digest(ifd, payload, "sha256", salt, &dig);
    close(ifd);
    if (!dok) {
      mr.message = "Failed hashing init_boot";
      return mr;
    }
    ib_hash_desc = encode_hash_descriptor("init_boot", payload, "sha256", salt, dig, 0);
  }

  // 3) Rebuild vbmeta: replace/insert init_boot HASH + props + ensure vbmeta_system chain uses pubkey!
  std::vector<std::vector<uint8_t>> new_vbm_descs;
  bool has_ib_hash = false;
  bool has_ib_prop = false;
  for (const auto& d : vbm.descriptors) {
    if ((d.tag == 2 || d.tag == 4) && d.partition_name == "init_boot") {
      if (!has_ib_hash) {
        new_vbm_descs.push_back(ib_hash_desc);
        has_ib_hash = true;
      }
      continue;
    }
    if (d.tag == 0 && d.prop_key.find("init_boot") != std::string::npos) {
      has_ib_prop = true;
      new_vbm_descs.push_back(d.raw);
      continue;
    }
    if (d.tag == 4 && d.partition_name == "vbmeta_system") {
      new_vbm_descs.push_back(
          encode_chain_descriptor("vbmeta_system", d.rollback_index_location, pubkey, d.flags));
      continue;
    }
    new_vbm_descs.push_back(d.raw);
  }
  if (!has_ib_prop) {
    for (const auto& p : migrated_ib_props) new_vbm_descs.push_back(p);
  }
  if (!has_ib_hash) {
    new_vbm_descs.push_back(ib_hash_desc);
  }

  std::vector<uint8_t> vbm_blob;
  if (!build_vbmeta_blob(new_vbm_descs, pkey.get(), alg_id, vbm.rollback_index, vbm.flags,
                         vbm.rollback_index_location, 0, &vbm_blob, nullptr, &err)) {
    mr.message = "Failed rebuilding vbmeta: " + err;
    return mr;
  }
  uint64_t vbm_sz = std::max<uint64_t>(vbm.file_size, 65536ULL);
  std::string tmp_vbm = vbmeta_out + ".gugu_tmp";
  int vfd = open(tmp_vbm.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
  if (vfd < 0) {
    mr.message = "Cannot create vbmeta output";
    return mr;
  }
  bool vok = write_all(vfd, vbm_blob.data(), vbm_blob.size()) &&
             write_zeros(vfd, vbm_sz - vbm_blob.size()) && (fsync(vfd) == 0);
  close(vfd);
  if (!vok || rename(tmp_vbm.c_str(), vbmeta_out.c_str()) != 0) {
    unlink(tmp_vbm.c_str());
    mr.message = "Failed writing migrated vbmeta";
    return mr;
  }

  mr.vbmeta_updated = true;
  mr.ok = true;
  mr.message = mr.vbmeta_system_had_init_boot
                   ? "已成功从 vbmeta_system 剥离 init_boot 并迁入 vbmeta（A17/358 免解兼容修正完成）"
                   : "vbmeta_system 已干净无 init_boot；已同步更新 vbmeta 中的 init_boot 哈希描述符";
  return mr;
}

ArbReport inspect_arb(const std::string& slot_suffix, const std::string& block_dir) {
  ArbReport rep;
  rep.slot_suffix = slot_suffix;

  std::string abl_dev = block_dir + "/abl" + slot_suffix;
  if (access(abl_dev.c_str(), R_OK) != 0) abl_dev = block_dir + "/abl";
  rep.abl = inspect_abl(abl_dev);

  std::string vbs_dev = block_dir + "/vbmeta_system" + slot_suffix;
  if (access(vbs_dev.c_str(), R_OK) != 0) vbs_dev = block_dir + "/vbmeta_system";
  rep.a17_358_vbmeta_system_layout = vbmeta_system_owns_init_boot(vbs_dev);

  static const char* kParts[] = {"vbmeta", "vbmeta_system", "boot", "recovery",
                                 "init_boot", "vendor_boot", "dtbo"};
  // Read chain rollback locations from vbmeta first.
  std::string vbm_dev = block_dir + "/vbmeta" + slot_suffix;
  if (access(vbm_dev.c_str(), R_OK) != 0) vbm_dev = block_dir + "/vbmeta";
  ImageAvbInfo vbm_info = inspect_image(vbm_dev);

  for (const char* name : kParts) {
    ArbEntry e;
    e.partition = name;
    std::string dev = block_dir + "/" + name + slot_suffix;
    if (access(dev.c_str(), R_OK) != 0) dev = block_dir + "/" + name;
    if (access(dev.c_str(), R_OK) == 0) {
      e.present = true;
      ImageAvbInfo info = inspect_image(dev);
      if (info.has_avb) {
        e.rollback_index = info.rollback_index;
        e.human_date = format_rollback_date(info.rollback_index);
        rep.max_avb_rollback = std::max(rep.max_avb_rollback, info.rollback_index);
      }
      for (const auto& d : vbm_info.descriptors) {
        if (d.tag == 4 && d.partition_name == name) {
          e.rollback_location = d.rollback_index_location;
          break;
        }
      }
    }
    rep.entries.push_back(std::move(e));
  }

  rep.summary = "槽位 " + slot_suffix + " 最高 AVB 回滚索引: " +
                std::to_string(rep.max_avb_rollback) + " (" +
                format_rollback_date(rep.max_avb_rollback) + ") · " +
                (rep.abl.is_legacy_aosp_compatible ? "旧版兼容 ABL" : "新版 A17/358 ABL") +
                (rep.a17_358_vbmeta_system_layout ? " · vbmeta_system含init_boot(需迁移)" : "");
  return rep;
}

}  // namespace gugu_avb
