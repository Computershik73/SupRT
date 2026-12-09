// Sup's tst_keystore (sup/tests/tst_keystore.cpp) on googletest: auth.db -
// baileys' Signal key store and the creds.

#include <gtest/gtest.h>

#include "testutil.h"

#include "auth/authstore.h"
#include "auth/creds.h"

using namespace sup;

// baileys' SignalKeyStore contract: missing ids absent, nullopt deletes.
TEST(Keystore, keyStoreContract)
{
    TempDir dir;
    auth::AuthStore store(dir.file("auth.db"));
    wa::auth::SignalKeyStore &keys = *store.state().keys;

    wa::auth::KeyDataSet put;
    put["session"]["a.0"] = std::string("{\"s\":1}");
    put["session"]["b.0"] = std::string("\x00\x01\xff", 3);  // binary-safe
    put["pre-key"]["7"] = std::string("{\"k\":7}");
    keys.set(put);

    wa::auth::KeyValues got = keys.get("session", {"a.0", "b.0", "missing"});
    ASSERT_EQ(got.size(), size_t(2));
    ASSERT_EQ(got["a.0"], std::string("{\"s\":1}"));
    ASSERT_EQ(got["b.0"], std::string("\x00\x01\xff", 3));
    ASSERT_EQ(keys.get("pre-key", {"7"}).size(), size_t(1));

    wa::auth::KeyDataSet del;
    del["session"]["a.0"] = std::nullopt;
    keys.set(del);
    ASSERT_EQ(keys.get("session", {"a.0"}).size(), size_t(0));
    ASSERT_EQ(keys.get("session", {"b.0"}).size(), size_t(1));
}

TEST(Keystore, keysAndCredsSurviveReopen)
{
    TempDir dir;
    uint32_t regId = 0;
    {
        auth::AuthStore store(dir.file("auth.db"));
        ASSERT_TRUE(!store.registered());
        ASSERT_EQ(store.me(), std::string());
        regId = store.state().creds.registrationId;
        ASSERT_TRUE(regId != 0);
        wa::auth::KeyDataSet put;
        put["pre-key"]["1"] = std::string("{}");
        store.state().keys->set(put);
        wa::auth::AuthCreds c = store.state().creds;
        c.registered = true;
        c.me = wa::auth::Me{.id = "79001234567:3@s.whatsapp.net", .name = "Me"};
        store.saveCreds(c);
    }
    auth::AuthStore store(dir.file("auth.db"));
    ASSERT_EQ(store.state().creds.registrationId, regId);
    ASSERT_TRUE(store.registered());
    ASSERT_EQ(store.me(), std::string("79001234567:3@s.whatsapp.net"));
    ASSERT_EQ(store.state().keys->get("pre-key", {"1"}).size(), size_t(1));
}

// A pairing-code request sets creds.me before pairing succeeds: not registered.
TEST(Keystore, meWithoutRegistrationIsNotPaired)
{
    TempDir dir;
    auth::AuthStore store(dir.file("auth.db"));
    store.state().creds.me = wa::auth::Me{.id = "79001234567@s.whatsapp.net", .name = "~"};
    ASSERT_TRUE(!store.registered());
    ASSERT_EQ(store.me(), std::string());
}

TEST(Keystore, resetStartsOver)
{
    TempDir dir;
    auth::AuthStore store(dir.file("auth.db"));
    const auto oldNoise = store.state().creds.noiseKey.pub;
    wa::auth::KeyDataSet put;
    put["session"]["a.0"] = std::string("{}");
    store.state().keys->set(put);
    ASSERT_EQ(store.state().keys->get("session", {"a.0"}).size(), size_t(1));  // now cached too

    store.reset();
    ASSERT_EQ(store.state().keys->get("session", {"a.0"}).size(), size_t(0));
    ASSERT_TRUE(store.state().creds.noiseKey.pub != oldNoise);

    auth::AuthStore reopened(dir.file("auth.db"));
    ASSERT_TRUE(reopened.state().creds.noiseKey.pub == store.state().creds.noiseKey.pub);
}

