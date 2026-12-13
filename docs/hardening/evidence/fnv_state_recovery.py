"""FNV-1a admission-tag state recovery (risk R-01).

From one drive reply (token id, projection bytes, tag) a guest inverts every
post-salt FNV step and recovers the internal state after the salt. With that
state it computes the tag of any (id, bytes) pair without knowing the salt.
Mirrors core/projection_registry.cc tagFor(). Run: python3 fnv_state_recovery.py
"""

MASK = (1 << 64) - 1
PRIME = 0x100000001B3
PRIME_INV = pow(PRIME, -1, 1 << 64)
OFFSET = 0xCBF29CE484222325


def mix(state, data):
    for byte in data:
        state = ((state ^ byte) * PRIME) & MASK
    return state


def unmix(state, data):
    for byte in reversed(data):
        state = ((state * PRIME_INV) & MASK) ^ byte
    return state


def le64(value):
    return bytes((value >> (8 * i)) & 0xFF for i in range(8))


def daemon_tag(salt, token_id, projection):
    return mix(mix(mix(OFFSET, le64(salt)), le64(token_id)), projection)


def main():
    salt = 0x5EC12E7D00C0FFEE  # unknown to the guest
    observed_id, observed_bytes = 1, b'{"id":"root","type":"Column","children":[]}'
    observed_tag = daemon_tag(salt, observed_id, observed_bytes)

    post_salt = unmix(observed_tag, le64(observed_id) + observed_bytes)

    forged_id, forged_bytes = 7, b'{"id":"root","type":"Button","action":"purchase"}'
    predicted = mix(mix(post_salt, le64(forged_id)), forged_bytes)
    ok = predicted == daemon_tag(salt, forged_id, forged_bytes)
    print(f"post-salt state recovered; arbitrary tag predicted correctly: {ok}")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
