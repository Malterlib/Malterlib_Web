// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Test/Test>
#include <Mib/Web/HTTP/URL>

using namespace NMib;
using namespace NMib::NStr;
using namespace NMib::NWeb;

// CUrl's documented URL form applies to these RFC 3986 cases.
//   <scheme>://[<user>[:<pass>]@]<host>[:<port>]/<path>[?<query>][#<fragment>]
// where the path is a list of percent-decoded segments and an empty path (path-abempty) is valid.
struct CURL_Tests : public NMib::NTest::CTest
{
	void f_DoTests();
};

void CURL_Tests::f_DoTests()
{
	DMibTestSuite("Scheme")
	{
		{
			DMibTestPath("https");
			NHTTP::CUrl Url("https://host/");
			DMibExpectTrue(Url.f_HasScheme());
			DMibExpect(Url.f_GetScheme(), ==, "https");
		}

		{
			DMibTestPath("case preserved");
			NHTTP::CUrl Url("HtTpS://host/");
			DMibExpect(Url.f_GetScheme(), ==, "HtTpS");
		}

		{
			DMibTestPath("custom scheme with + - .");
			NHTTP::CUrl Url("git+ssh://host/repo");
			DMibExpect(Url.f_GetScheme(), ==, "git+ssh");
		}
	};

	DMibTestSuite("Host and port")
	{
		{
			DMibTestPath("host only");
			NHTTP::CUrl Url("https://example.com/");
			DMibExpectTrue(Url.f_HasHost());
			DMibExpect(Url.f_GetHost(), ==, "example.com");
			DMibExpectFalse(Url.f_HasPort());
		}

		{
			DMibTestPath("host and port");
			NHTTP::CUrl Url("https://example.com:8443/");
			DMibExpect(Url.f_GetHost(), ==, "example.com");
			DMibExpectTrue(Url.f_HasPort());
			DMibExpect(Url.f_GetPort(), ==, uint16(8443));
		}

		{
			DMibTestPath("percent decoded host");
			NHTTP::CUrl Url("https://ex%41mple.com/");
			DMibExpect(Url.f_GetHost(), ==, "exAmple.com");
		}
	};

	DMibTestSuite("IPv6 host")
	{
		{
			DMibTestPath("brackets with port");
			NHTTP::CUrl Url("http://[2001:db8::1]:8080/path");
			DMibExpectTrue(Url.f_HasHost());
			DMibExpect(Url.f_GetHost(), ==, "2001:db8::1");
			DMibExpect(Url.f_GetPort(), ==, uint16(8080));
		}

		{
			DMibTestPath("brackets without port");
			NHTTP::CUrl Url("http://[::1]/");
			DMibExpect(Url.f_GetHost(), ==, "::1");
			DMibExpectFalse(Url.f_HasPort());
		}
	};

	DMibTestSuite("Bracketed unix host")
	{
		{
			DMibTestPath("at sign in host is not userinfo");
			NHTTP::CUrl Url("wss://[UNIX(666):/tmp/a@b/App.socket]/");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpectFalse(Url.f_HasUsername());
			DMibExpectFalse(Url.f_HasPort());
			DMibExpect(Url.f_GetHost(), ==, "UNIX(666):/tmp/a@b/App.socket");
			DMibExpect(Url.f_GetPath().f_GetLen(), ==, umint(0));
		}

		{
			DMibTestPath("userinfo before host with at sign");
			NHTTP::CUrl Url("wss://user:pa%40ss@[UNIX(666):/tmp/a@b/App.socket]:1234/");
			DMibExpect(Url.f_GetUsername(), ==, "user");
			DMibExpect(Url.f_GetPassword(), ==, "pa@ss");
			DMibExpect(Url.f_GetHost(), ==, "UNIX(666):/tmp/a@b/App.socket");
			DMibExpect(Url.f_GetPort(), ==, uint16(1234));
		}

		{
			DMibTestPath("userinfo with literal brackets before host");
			NHTTP::CUrl Url("http://user:pass[123]@[UNIX:/tmp/server.sock]/");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpect(Url.f_GetUsername(), ==, "user");
			DMibExpect(Url.f_GetPassword(), ==, "pass[123]");
			DMibExpect(Url.f_GetHost(), ==, "UNIX:/tmp/server.sock");
			DMibExpectFalse(Url.f_HasPort());
		}

		{
			DMibTestPath("userinfo with literal brackets before host with at sign");
			NHTTP::CUrl Url("http://user:pass[123]@[UNIX:/tmp/a@b/server.sock]:1234/");
			DMibExpect(Url.f_GetUsername(), ==, "user");
			DMibExpect(Url.f_GetPassword(), ==, "pass[123]");
			DMibExpect(Url.f_GetHost(), ==, "UNIX:/tmp/a@b/server.sock");
			DMibExpect(Url.f_GetPort(), ==, uint16(1234));
		}

		{
			DMibTestPath("round trip with reserved characters");
			CStr Host = "UNIX(666):/tmp/a@b%c[d]e/App.socket";
			NHTTP::CUrl Url("wss://[{}]/"_f << NHTTP::CUrl::fs_PercentEncode(Host, "[]%@", NHTTP::EEncodeFlag_None));
			DMibExpectTrue(Url.f_IsValid());
			DMibExpect(Url.f_GetHost(), ==, Host);

			CStr Encoded = Url.f_Encode();
			DMibExpect(Encoded.f_Find("@"), <, aint(0));

			NHTTP::CUrl Decoded(Encoded);
			DMibExpectTrue(Decoded.f_IsValid());
			DMibExpectFalse(Decoded.f_HasUsername());
			DMibExpect(Decoded.f_GetHost(), ==, Host);
			DMibExpect(Decoded, ==, Url);
			DMibExpect(Decoded.f_Encode(), ==, Encoded);
		}

		{
			DMibTestPath("earlier encoding without at sign is unchanged");
			CStr Encoded = "wss://[UNIX(666):/tmp/Root%20Dir/App.socket]/";
			NHTTP::CUrl Url(Encoded);
			DMibExpect(Url.f_GetHost(), ==, "UNIX(666):/tmp/Root Dir/App.socket");
			DMibExpect(Url.f_Encode(), ==, Encoded);
		}

		{
			DMibTestPath("earlier encoding with literal at sign");
			NHTTP::CUrl Url("wsa://[UNIX(666):/tmp/a@b/App.wsa.socket]/");
			DMibExpectFalse(Url.f_HasUsername());
			DMibExpect(Url.f_GetHost(), ==, "UNIX(666):/tmp/a@b/App.wsa.socket");

			NHTTP::CUrl Reencoded(Url.f_Encode());
			DMibExpect(Reencoded, ==, Url);
		}
	};

	DMibTestSuite("Userinfo")
	{
		{
			DMibTestPath("user and password");
			NHTTP::CUrl Url("https://user:secret@host/");
			DMibExpectTrue(Url.f_HasUsername());
			DMibExpect(Url.f_GetUsername(), ==, "user");
			DMibExpectTrue(Url.f_HasPassword());
			DMibExpect(Url.f_GetPassword(), ==, "secret");
			DMibExpect(Url.f_GetHost(), ==, "host");
		}

		{
			DMibTestPath("user only");
			NHTTP::CUrl Url("https://user@host/");
			DMibExpectTrue(Url.f_HasUsername());
			DMibExpect(Url.f_GetUsername(), ==, "user");
			DMibExpectFalse(Url.f_HasPassword());
			DMibExpect(Url.f_GetHost(), ==, "host");
		}

		{
			DMibTestPath("percent decoded userinfo");
			NHTTP::CUrl Url("https://us%20er:pa%40ss@host/");
			DMibExpect(Url.f_GetUsername(), ==, "us er");
			DMibExpect(Url.f_GetPassword(), ==, "pa@ss");
		}

		{
			DMibTestPath("user starting with literal bracket");
			NHTTP::CUrl Url("https://[team]:secret@example.com/");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpect(Url.f_GetUsername(), ==, "[team]");
			DMibExpect(Url.f_GetPassword(), ==, "secret");
			DMibExpect(Url.f_GetHost(), ==, "example.com");
			DMibExpectFalse(Url.f_HasPort());
		}

		{
			DMibTestPath("user starting with unclosed literal bracket");
			NHTTP::CUrl Url("https://[team@example.com");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpect(Url.f_GetUsername(), ==, "[team");
			DMibExpect(Url.f_GetHost(), ==, "example.com");
			DMibExpectFalse(Url.f_HasPort());
		}

		{
			DMibTestPath("password with unclosed literal bracket before bracketed query key");
			NHTTP::CUrl Url("https://user:pa[ss@example.com:8443?fields[]=name");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpect(Url.f_GetUsername(), ==, "user");
			DMibExpect(Url.f_GetPassword(), ==, "pa[ss");
			DMibExpect(Url.f_GetHost(), ==, "example.com");
			DMibExpect(Url.f_GetPort(), ==, uint16(8443));
			DMibExpect(Url.f_GetQuery().f_GetLen(), ==, umint(1));
			DMibExpect(Url.f_GetQuery()[0].m_Key, ==, "fields[]");
			DMibExpect(Url.f_GetQuery()[0].m_Value, ==, "name");
		}

		{
			DMibTestPath("user starting with literal bracket before bracketed host");
			NHTTP::CUrl Url("https://[team]@[UNIX:/tmp/a@b/server.sock]:1234/");
			DMibExpect(Url.f_GetUsername(), ==, "[team]");
			DMibExpect(Url.f_GetHost(), ==, "UNIX:/tmp/a@b/server.sock");
			DMibExpect(Url.f_GetPort(), ==, uint16(1234));
		}

		{
			DMibTestPath("bracketed host with port");
			NHTTP::CUrl Url("https://[::1]:8080/");
			DMibExpectFalse(Url.f_HasUsername());
			DMibExpect(Url.f_GetHost(), ==, "::1");
			DMibExpect(Url.f_GetPort(), ==, uint16(8080));
		}
	};

	DMibTestSuite("Path")
	{
		{
			DMibTestPath("multiple segments");
			NHTTP::CUrl Url("https://host/a/b/c");
			DMibExpect(Url.f_GetPath().f_GetLen(), ==, umint(3));
			DMibExpect(Url.f_GetFullPath(), ==, "/a/b/c");
		}

		{
			DMibTestPath("root path");
			NHTTP::CUrl Url("https://host/");
			DMibExpect(Url.f_GetPath().f_GetLen(), ==, umint(0));
			DMibExpect(Url.f_GetFullPath(), ==, "/");
		}

		{
			DMibTestPath("percent decoded segment with encoded slash");
			NHTTP::CUrl Url("https://host/a%2Fb/c");
			DMibExpect(Url.f_GetPath().f_GetLen(), ==, umint(2));
			DMibExpect(Url.f_GetPath()[0], ==, "a/b");
			DMibExpect(Url.f_GetPath()[1], ==, "c");
		}
	};

	DMibTestSuite("Query")
	{
		{
			DMibTestPath("key value pairs");
			NHTTP::CUrl Url("https://host/?a=1&b=2");
			DMibExpectTrue(Url.f_HasQuery());
			DMibExpect(Url.f_GetQuery().f_GetLen(), ==, umint(2));
			DMibExpect(Url.f_GetQuery()[0].m_Key, ==, "a");
			DMibExpect(Url.f_GetQuery()[0].m_Value, ==, "1");
			DMibExpect(Url.f_GetQuery()[1].m_Key, ==, "b");
			DMibExpect(Url.f_GetQuery()[1].m_Value, ==, "2");
		}

		{
			DMibTestPath("empty value and key only");
			NHTTP::CUrl Url("https://host/?a=&b");
			DMibExpect(Url.f_GetQuery().f_GetLen(), ==, umint(2));
			DMibExpect(Url.f_GetQuery()[0].m_Value, ==, "");
			DMibExpect(Url.f_GetQuery()[1].m_Key, ==, "b");
			DMibExpect(Url.f_GetQuery()[1].m_Value, ==, "");
		}

		{
			DMibTestPath("percent decoded value");
			NHTTP::CUrl Url("https://host/?q=hello%20world%26more");
			DMibExpect(Url.f_GetQuery()[0].m_Value, ==, "hello world&more");
		}
	};

	DMibTestSuite("Fragment")
	{
		{
			DMibTestPath("simple fragment");
			NHTTP::CUrl Url("https://host/path#section");
			DMibExpectTrue(Url.f_HasFragment());
			DMibExpect(Url.f_GetFragment(), ==, "section");
		}

		{
			DMibTestPath("percent decoded fragment");
			NHTTP::CUrl Url("https://host/#a%20b");
			DMibExpect(Url.f_GetFragment(), ==, "a b");
		}

		{
			DMibTestPath("empty fragment");
			NHTTP::CUrl Url("https://host/path#");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpectTrue(Url.f_HasFragment());
			DMibExpect(Url.f_GetFragment(), ==, "");
		}
	};

	// RFC 3986 path-abempty: an authority-form URI may have an empty path (no trailing '/').
	DMibTestSuite("Empty path")
	{
		{
			DMibTestPath("host only");
			NHTTP::CUrl Url("https://host");
			DMibExpectTrue(Url.f_IsValid());
			DMibExpectTrue(Url.f_HasHost());
			DMibExpect(Url.f_GetHost(), ==, "host");
			DMibExpect(Url.f_GetFullPath(), ==, "/");
		}

		{
			DMibTestPath("host and port");
			NHTTP::CUrl Url("https://host:18443");
			DMibExpect(Url.f_GetHost(), ==, "host");
			DMibExpect(Url.f_GetPort(), ==, uint16(18443));
		}

		{
			DMibTestPath("empty path with query");
			NHTTP::CUrl Url("https://host?a=1");
			DMibExpect(Url.f_GetHost(), ==, "host");
			DMibExpectFalse(Url.f_HasPort());
			DMibExpect(Url.f_GetQuery()[0].m_Key, ==, "a");
		}

		{
			DMibTestPath("empty path with fragment");
			NHTTP::CUrl Url("https://host:8443#frag");
			DMibExpect(Url.f_GetHost(), ==, "host");
			DMibExpect(Url.f_GetPort(), ==, uint16(8443));
			DMibExpect(Url.f_GetFragment(), ==, "frag");
		}

		{
			DMibTestPath("empty path with slash in query");
			NHTTP::CURL Url("https://host?redirect=/inbox");
			DMibExpect(Url.f_GetHost(), ==, "host");
			DMibExpect(Url.f_GetFullPath(), ==, "/");
			DMibExpect(Url.f_GetQuery().f_GetLen(), ==, umint(1));
			DMibExpect(Url.f_GetQuery()[0].m_Value, ==, "/inbox");
		}

		{
			DMibTestPath("empty path with slash in fragment");
			NHTTP::CURL Url("https://host#/inbox");
			DMibExpect(Url.f_GetHost(), ==, "host");
			DMibExpect(Url.f_GetFullPath(), ==, "/");
			DMibExpect(Url.f_GetFragment(), ==, "/inbox");
		}

		{
			DMibTestPath("empty path with userinfo and bracketed at sign in query");
			NHTTP::CURL Url("https://ana:secret@example.com?target=bob@[::1]/inbox");
			DMibExpect(Url.f_GetUsername(), ==, "ana");
			DMibExpect(Url.f_GetPassword(), ==, "secret");
			DMibExpect(Url.f_GetHost(), ==, "example.com");
			DMibExpect(Url.f_GetQuery().f_GetLen(), ==, umint(1));
			DMibExpect(Url.f_GetQuery()[0].m_Value, ==, "bob@[::1]/inbox");
		}
	};

	DMibTestSuite("Default port from scheme")
	{
		{
			DMibTestPath("http default 80");
			NHTTP::CUrl Url("http://host/");
			DMibExpect(Url.f_GetPortFromScheme(), ==, uint16(80));
		}

		{
			DMibTestPath("https default 443");
			NHTTP::CUrl Url("https://host/");
			DMibExpect(Url.f_GetPortFromScheme(), ==, uint16(443));
		}

		{
			DMibTestPath("wss default 443");
			NHTTP::CUrl Url("wss://host/");
			DMibExpect(Url.f_GetPortFromScheme(), ==, uint16(443));
		}

		{
			DMibTestPath("explicit port overrides scheme default");
			NHTTP::CUrl Url("https://host:9000/");
			DMibExpect(Url.f_GetPortFromScheme(), ==, uint16(9000));
		}
	};

	DMibTestSuite("Encode round-trip")
	{
		{
			DMibTestPath("full url is stable");
			NStr::CStr Input = "https://example.com:8443/api/path?x=1&y=2#frag";
			NHTTP::CUrl Url(Input);
			DMibExpect(Url.f_Encode(), ==, Input);
		}

		{
			DMibTestPath("empty path encodes a trailing slash");
			NHTTP::CUrl Url("https://host:8443");
			DMibExpect(Url.f_Encode(), ==, "https://host:8443/");
		}
	};

	DMibTestSuite("Invalid input")
	{
		{
			DMibTestPath("empty string");
			NHTTP::CUrl Url;
			DMibExpectFalse(Url.f_Decode(""));
			DMibExpectFalse(Url.f_IsValid());
		}

		{
			DMibTestPath("scheme-less reference without separator");
			NHTTP::CUrl Url;
			DMibExpectFalse(Url.f_Decode("notaurl"));
		}
	};
}

DMibTestRegister(CURL_Tests, Malterlib::Web);
