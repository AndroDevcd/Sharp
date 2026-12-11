//
// TLS for the SERVER side of a connection, over the library BearSSL (runtime/third_party/bearssl, MIT licence): the numbers 401 to 409 of `which`
// (the first of the `misc` area's range, runtime/interrupts/native/area_misc.cpp, hands them here).
//
// BearSSL is a state machine that touches no socket and asks the system for nothing: the caller gives it the bytes that arrived and takes the
// bytes that are to be sent. So the sockets, the waiting, the timeouts and the choice of the certificate by the name the client asked for stay in
// Sharp (std.net, tls_server.sharp); only the cryptography and the record layer are here.
//
//      ebx: which function                  what is on the stack, and what comes back
//      401 certificates and key, made       pop: the protocol names for ALPN (text, comma between them; null: none), the key (DER: PKCS#8,
//                                           PKCS#1 or SEC1), the chain (each certificate DER, a 4-byte big-endian length before it);
//                                           ebx: a handle (> 0), or -2 the chain cannot be read, -3 the key cannot be read or is of a kind
//                                           this does not do, -4 the key is not the one of the first certificate, -5 out of memory
//      402 certificates and key, released   ecx: the handle (kept alive by the sessions that use it until they end)
//      403 a session (one connection)       pop: 32 bytes of entropy from the system; ecx: the certificates' handle; ebx: a handle (> 0)
//      404 a session, released              ecx: the handle
//      405 pump                             pop: the bytes to send to the other side (plain; null: none), the bytes that arrived (encrypted;
//                                           null: none); ecx: the session, egx: the most plain bytes to hand back;
//                                           push: the plain bytes that were received (null: none), the encrypted bytes to send (null: none),
//                                           a status (_int64[6]): [0] the state (1 closed, 2 has bytes to send, 4 wants bytes that arrived,
//                                           8 takes plain bytes, 16 has plain bytes), [1] how many of the arrived bytes were taken, [2] how
//                                           many of the plain ones were taken, [3] the error (0: none; BearSSL's number; 256 + alert when the
//                                           other side sent an alert), [4] 1 once the handshake is done, [5] the protocol version
//      406 closing                          ecx: the session: starts TLS's goodbye (pump then hands over the last bytes)
//      407 what the session knows           ecx: the session, egx: 1 the name the client asked for (SNI), 2 the protocol agreed on (ALPN),
//                                           3 the cipher suite's number; push: the text (null: none); ebx: the number (3) or the length
//      anything else                        ebx: -1
//
// Nothing of the VM is made while BearSSL works on an array: the results are collected in buffers of C++ and become arrays at the end.
//
#include "../native_areas.h"
#include "../../third_party/bearssl/bearssl.h"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct tls_credentials {
    std::atomic<int> users;
    std::vector<unsigned char> chain_data;
    std::vector<br_x509_certificate> chain;
    br_skey_decoder_context key;                    // holds the private key the pointers below point into
    int key_type = 0;
    std::string names;                              // ALPN: the names, each ended by 0
    std::vector<const char*> name_list;
};

struct tls_session {
    tls_credentials *credentials;
    br_ssl_server_context context;
    unsigned char buffer[BR_SSL_BUFSIZE_BIDI];
};

void release_credentials(tls_credentials *c) {
    if(c->users.fetch_sub(1) == 1) delete c;
}

const uint8_t* bytes_of(sharp_object *data, size_t &count) {
    count = 0;
    if(data == nullptr) return nullptr;
    if(!data->holds_numbers() || !data->holds_bytes())
        throw vm_exception(vm.ill_state_except, "TLS works on an array of bytes (an _int8[])");
    count = data->length();
    return data->elements<uint8_t>();
}

void push_bytes(const uint8_t *bytes, size_t count) {
    auto task = thread_self->task;
    if(count == 0) {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
        return;
    }
    sharp_object *made = create_object((Int) count, type_int8);
    memcpy(made->elements<uint8_t>(), bytes, count);
    copy_object(&push_stack_object, made);
}

tls_credentials* credentials_of(Int handle) {
    if(handle <= 0) throw vm_exception(vm.ill_state_except, "TLS: no certificates");
    return (tls_credentials*) (intptr_t) handle;
}

tls_session* session_of(Int handle) {
    if(handle <= 0) throw vm_exception(vm.ill_state_except, "TLS: no session");
    return (tls_session*) (intptr_t) handle;
}

/** the certificates and key: decoded and checked; a handle, or the negative answer */
Int make_credentials(const uint8_t *chain, size_t chain_size, const uint8_t *key, size_t key_size, const uint8_t *alpn, size_t alpn_size) {
    auto *made = new (std::nothrow) tls_credentials();
    if(made == nullptr) return -5;
    made->users = 1;
    // the chain: certificates, each with its length in front
    size_t at = 0;
    std::vector<std::pair<size_t, size_t>> places;
    while(at < chain_size) {
        if(chain_size - at < 4) { delete made; return -2; }
        size_t length = ((size_t) chain[at] << 24) | ((size_t) chain[at + 1] << 16) | ((size_t) chain[at + 2] << 8) | chain[at + 3];
        at += 4;
        if(length == 0 || length > chain_size - at || places.size() >= 16) { delete made; return -2; }
        places.push_back({at, length});
        at += length;
    }
    if(places.empty()) { delete made; return -2; }
    made->chain_data.assign(chain, chain + chain_size);
    for(auto &p : places) {
        br_x509_certificate c;
        c.data = made->chain_data.data() + p.first;
        c.data_len = p.second;
        made->chain.push_back(c);
    }
    // the first one must be a certificate BearSSL can read, and say whose public key it holds
    br_x509_decoder_context decoder;
    br_x509_decoder_init(&decoder, nullptr, nullptr);
    br_x509_decoder_push(&decoder, made->chain[0].data, made->chain[0].data_len);
    if(br_x509_decoder_last_error(&decoder) != 0) { delete made; return -2; }
    br_x509_pkey *certified = br_x509_decoder_get_pkey(&decoder);
    if(certified == nullptr) { delete made; return -2; }
    // the key
    br_skey_decoder_init(&made->key);
    br_skey_decoder_push(&made->key, key, key_size);
    if(br_skey_decoder_last_error(&made->key) != 0) { delete made; return -3; }
    made->key_type = br_skey_decoder_key_type(&made->key);
    if(made->key_type == BR_KEYTYPE_RSA && certified->key_type == BR_KEYTYPE_RSA) {
        const br_rsa_private_key *sk = br_skey_decoder_get_rsa(&made->key);
        std::vector<unsigned char> modulus((sk->n_bitlen + 7) / 8 + 8);
        size_t n = br_rsa_i31_compute_modulus(modulus.data(), sk);
        if(n == 0) { delete made; return -3; }
        const br_rsa_public_key &pk = certified->key.rsa;
        const unsigned char *a = modulus.data();
        const unsigned char *b = pk.n;
        size_t an = n, bn = pk.nlen;
        while(an > 0 && *a == 0) { a++; an--; }
        while(bn > 0 && *b == 0) { b++; bn--; }
        if(an != bn || memcmp(a, b, an) != 0) { delete made; return -4; }
    } else if(made->key_type == BR_KEYTYPE_EC && certified->key_type == BR_KEYTYPE_EC) {
        const br_ec_private_key *sk = br_skey_decoder_get_ec(&made->key);
        const br_ec_impl *impl = br_ec_get_default();
        unsigned char point[BR_EC_KBUF_PUB_MAX_SIZE];
        br_ec_public_key pk;
        size_t n = br_ec_compute_pub(impl, &pk, point, sk);
        if(n == 0 || pk.qlen != certified->key.ec.qlen || memcmp(pk.q, certified->key.ec.q, pk.qlen) != 0 || sk->curve != certified->key.ec.curve) {
            delete made;
            return -4;
        }
    } else if(made->key_type == BR_KEYTYPE_RSA || made->key_type == BR_KEYTYPE_EC) {
        delete made;
        return -4;      // an RSA key for an EC certificate or the other way round
    } else {
        delete made;
        return -3;
    }
    // ALPN names
    for(size_t i = 0; i < alpn_size; i++) {
        if(alpn[i] == ',') made->names.push_back('\0');
        else made->names.push_back((char) alpn[i]);
    }
    if(alpn_size > 0) {
        made->names.push_back('\0');
        const char *p = made->names.data();
        const char *end = p + made->names.size();
        while(p < end) {
            if(*p != '\0') made->name_list.push_back(p);
            p += strlen(p) + 1;
        }
    }
    return (Int) (intptr_t) made;
}

/** only what has forward secrecy and an authenticated cipher; TLS 1.2 (BearSSL has no 1.3) */
void make_session(tls_session *s, const uint8_t *entropy) {
    tls_credentials *c = s->credentials;
    static const uint16_t rsa_suites[] = {
        BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384 };
    static const uint16_t ec_suites[] = {
        BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256, BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384 };
    if(c->key_type == BR_KEYTYPE_RSA) {
        br_ssl_server_init_full_rsa(&s->context, c->chain.data(), c->chain.size(), br_skey_decoder_get_rsa(&c->key));
        br_ssl_engine_set_suites(&s->context.eng, rsa_suites, 3);
    } else {
        br_ssl_server_init_full_ec(&s->context, c->chain.data(), c->chain.size(), BR_KEYTYPE_EC, br_skey_decoder_get_ec(&c->key));
        br_ssl_engine_set_suites(&s->context.eng, ec_suites, 3);
    }
    br_ssl_engine_set_versions(&s->context.eng, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_buffer(&s->context.eng, s->buffer, sizeof s->buffer, 1);
    if(!c->name_list.empty()) br_ssl_engine_set_protocol_names(&s->context.eng, c->name_list.data(), c->name_list.size());
    br_ssl_engine_inject_entropy(&s->context.eng, entropy, 32);
    br_ssl_server_reset(&s->context);
}

}   // namespace

void op_native_area_tls(Int which) {
    auto task = thread_self->task;
    if(which == 401) {
        size_t chain_size, key_size, alpn_size;
        const uint8_t *alpn = bytes_of(pop_stack_object.o, alpn_size);
        const uint8_t *key = bytes_of(pop_stack_object.o, key_size);
        const uint8_t *chain = bytes_of(pop_stack_object.o, chain_size);
        if(chain == nullptr || key == nullptr) { registers[EBX].i = chain == nullptr ? -2 : -3; return; }
        registers[EBX].i = make_credentials(chain, chain_size, key, key_size, alpn, alpn_size);
        return;
    }
    if(which == 402) {
        release_credentials(credentials_of(registers[ECX].i));
        registers[EBX].i = 1;
        return;
    }
    if(which == 403) {
        size_t count;
        const uint8_t *entropy = bytes_of(pop_stack_object.o, count);
        if(entropy == nullptr || count < 32) throw vm_exception(vm.ill_state_except, "a TLS session needs 32 bytes of entropy");
        tls_credentials *c = credentials_of(registers[ECX].i);
        auto *s = (tls_session*) calloc(1, sizeof(tls_session));
        if(s == nullptr) { registers[EBX].i = -5; return; }
        c->users.fetch_add(1);
        s->credentials = c;
        make_session(s, entropy);
        registers[EBX].i = (Int) (intptr_t) s;
        return;
    }
    if(which == 404) {
        tls_session *s = session_of(registers[ECX].i);
        release_credentials(s->credentials);
        memset(s, 0, sizeof(tls_session));      // (the keys of the connection do not stay in freed memory)
        free(s);
        registers[EBX].i = 1;
        return;
    }
    if(which == 405) {
        size_t arrived_size, plain_size;
        const uint8_t *arrived = bytes_of(pop_stack_object.o, arrived_size);
        const uint8_t *plain = bytes_of(pop_stack_object.o, plain_size);
        tls_session *s = session_of(registers[ECX].i);
        size_t most = registers[EGX].i < 0 ? 0 : (size_t) registers[EGX].i;
        br_ssl_engine_context *engine = &s->context.eng;
        std::vector<uint8_t> to_send, received;
        size_t took_arrived = 0, took_plain = 0;
        bool flushed = false;
        while(true) {
            unsigned state = br_ssl_engine_current_state(engine);
            size_t length;
            unsigned char *buffer;
            if(state & BR_SSL_CLOSED) break;
            if(state & BR_SSL_SENDREC) {
                buffer = br_ssl_engine_sendrec_buf(engine, &length);
                to_send.insert(to_send.end(), buffer, buffer + length);
                br_ssl_engine_sendrec_ack(engine, length);
                continue;
            }
            if((state & BR_SSL_RECVAPP) && received.size() < most) {
                buffer = br_ssl_engine_recvapp_buf(engine, &length);
                size_t take = std::min(length, most - received.size());
                received.insert(received.end(), buffer, buffer + take);
                br_ssl_engine_recvapp_ack(engine, take);
                continue;
            }
            if((state & BR_SSL_RECVREC) && took_arrived < arrived_size) {
                buffer = br_ssl_engine_recvrec_buf(engine, &length);
                size_t take = std::min(length, arrived_size - took_arrived);
                memcpy(buffer, arrived + took_arrived, take);
                br_ssl_engine_recvrec_ack(engine, take);
                took_arrived += take;
                continue;
            }
            if((state & BR_SSL_SENDAPP) && took_plain < plain_size) {
                buffer = br_ssl_engine_sendapp_buf(engine, &length);
                size_t take = std::min(length, plain_size - took_plain);
                memcpy(buffer, plain + took_plain, take);
                br_ssl_engine_sendapp_ack(engine, take);
                took_plain += take;
                continue;
            }
            if(plain_size > 0 && took_plain == plain_size && !flushed) {
                br_ssl_engine_flush(engine, 0);
                flushed = true;
                continue;
            }
            break;
        }
        unsigned state = br_ssl_engine_current_state(engine);
        int error = br_ssl_engine_last_error(engine);
        int64_t numbers[6];
        numbers[0] = state;
        numbers[1] = (int64_t) took_arrived;
        numbers[2] = (int64_t) took_plain;
        numbers[3] = error;
        numbers[4] = (state & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) != 0 || (state & BR_SSL_CLOSED) != 0 ? 1 : 0;
        numbers[5] = br_ssl_engine_get_version(engine);
        // (the arguments are no longer used: memory may be asked of the VM from here). The first to be taken off the stack is the status.
        push_bytes(received.data(), received.size());
        push_bytes(to_send.data(), to_send.size());
        sharp_object *status = create_object(6, type_int64);
        memcpy(status->elements<int64_t>(), numbers, sizeof(numbers));
        copy_object(&push_stack_object, status);
        registers[EBX].i = 1;
        return;
    }
    if(which == 406) {
        br_ssl_engine_close(&session_of(registers[ECX].i)->context.eng);
        registers[EBX].i = 1;
        return;
    }
    if(which == 407) {
        tls_session *s = session_of(registers[ECX].i);
        br_ssl_engine_context *engine = &s->context.eng;
        const Int what = registers[EGX].i;
        if(what == 3) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            br_ssl_session_parameters parameters;
            br_ssl_engine_get_session_parameters(engine, &parameters);
            registers[EBX].i = parameters.cipher_suite;
            return;
        }
        std::string text;
        if(what == 1) {
            const char *name = br_ssl_engine_get_server_name(engine);
            if(name != nullptr) text = name;
        } else if(what == 2) {
            const char *chosen = br_ssl_engine_get_selected_protocol(engine);
            if(chosen != nullptr) text = chosen;
        }
        push_bytes((const uint8_t*) text.data(), text.size());
        registers[EBX].i = (Int) text.size();
        return;
    }
    registers[EBX].i = -1;
}
