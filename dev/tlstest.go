// Local HTTPS for reader-hub in the emulator, with a throwaway CA that only a TEST firmware trusts
// (mise run build-tls). Go's crypto/tls, as Caddy in front of the production reader-hub: same records
// (no max_fragment_length, so 16 KB records), same curves and suites. Stdlib only.
//
//	go run dev/tlstest.go ca                          # dev/out/tls/: CA, chain, key, reader_hub_test_ca.h (kept if present)
//	go run dev/tlstest.go proxy <upstream> [addr]     # HTTPS on addr (default 127.0.0.1:0) in front of upstream
//
// The chain mirrors Let's Encrypt's ECDSA one: a P-384 root (as ISRG Root X2), a P-384 intermediate (as E7)
// and a P-256 leaf (Caddy's default key), for 10.0.2.2 (the host as eink-qemu's guest sees it) and 127.0.0.1.
package main

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/pem"
	"fmt"
	"log"
	"math/big"
	"net"
	"net/http"
	"net/http/httputil"
	"net/url"
	"os"
	"path/filepath"
	"time"
)

const dir = "dev/out/tls"

func main() {
	switch {
	case len(os.Args) == 2 && os.Args[1] == "ca":
		makeCA()
	case (len(os.Args) == 3 || len(os.Args) == 4) && os.Args[1] == "proxy":
		addr := "127.0.0.1:0"
		if len(os.Args) == 4 {
			addr = os.Args[3]
		}
		proxy(os.Args[2], addr)
	default:
		log.Fatal("usage: go run dev/tlstest.go ca | proxy <upstream-url> [addr]")
	}
}

func makeCA() {
	if _, err := os.Stat(filepath.Join(dir, "chain.pem")); err == nil {
		fmt.Println(dir, "already has a CA; delete it for a new one")
		return
	}
	must(os.MkdirAll(dir, 0o755))
	// The guest's clock comes from the host (--rtc now) or SNTP: an hour of slack, the leaf valid 90 days.
	now := time.Now().Add(-time.Hour)
	rootKey, root := issue(elliptic.P384(), &x509.Certificate{
		Subject: pkix.Name{CommonName: "reader-xteink test root"}, IsCA: true,
		KeyUsage: x509.KeyUsageCertSign, BasicConstraintsValid: true,
		NotBefore: now, NotAfter: now.AddDate(5, 0, 0),
	}, nil, nil)
	interKey, inter := issue(elliptic.P384(), &x509.Certificate{
		Subject: pkix.Name{CommonName: "reader-xteink test intermediate"}, IsCA: true, MaxPathLenZero: true,
		KeyUsage: x509.KeyUsageCertSign | x509.KeyUsageDigitalSignature, BasicConstraintsValid: true,
		NotBefore: now, NotAfter: now.AddDate(3, 0, 0),
	}, root, rootKey)
	leafKey, leaf := issue(elliptic.P256(), &x509.Certificate{
		Subject: pkix.Name{CommonName: "10.0.2.2"},
		// wolfSSL's domain check reads DNS names only (no WOLFSSL_IP_ALT_NAME in the firmware): the IPs as both.
		DNSNames:    []string{"10.0.2.2", "127.0.0.1", "localhost"},
		IPAddresses: []net.IP{net.ParseIP("10.0.2.2"), net.ParseIP("127.0.0.1")},
		KeyUsage:    x509.KeyUsageDigitalSignature, ExtKeyUsage: []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth},
		NotBefore: now, NotAfter: now.AddDate(0, 0, 90),
	}, inter, interKey)

	rootPEM := pemOf("CERTIFICATE", root.Raw)
	write("ca.pem", rootPEM)
	write("chain.pem", append(pemOf("CERTIFICATE", leaf.Raw), pemOf("CERTIFICATE", inter.Raw)...))
	der, err := x509.MarshalECPrivateKey(leafKey)
	must(err)
	write("key.pem", pemOf("EC PRIVATE KEY", der))
	// Included by src/readerhub/certs.h in place of the ISRG roots when READER_HUB_TEST_CA is defined.
	write("reader_hub_test_ca.h", []byte("// dev/tlstest.go's throwaway CA: TEST firmware only (mise run build-tls).\n"+
		"constexpr char ROOT_CERTS[] = R\"PEM(\n"+string(rootPEM)+")PEM\";\n"))
	fmt.Println("wrote", dir, "(leaf valid until", leaf.NotAfter.Format(time.DateOnly)+")")
}

func issue(curve elliptic.Curve, tmpl, parent *x509.Certificate, parentKey *ecdsa.PrivateKey) (*ecdsa.PrivateKey, *x509.Certificate) {
	key, err := ecdsa.GenerateKey(curve, rand.Reader)
	must(err)
	tmpl.SerialNumber, err = rand.Int(rand.Reader, new(big.Int).Lsh(big.NewInt(1), 64))
	must(err)
	if parent == nil {
		parent, parentKey = tmpl, key
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, parent, &key.PublicKey, parentKey)
	must(err)
	cert, err := x509.ParseCertificate(der)
	must(err)
	return key, cert
}

func proxy(upstream, addr string) {
	target, err := url.Parse(upstream)
	must(err)
	cert, err := tls.LoadX509KeyPair(filepath.Join(dir, "chain.pem"), filepath.Join(dir, "key.pem"))
	must(err)
	ln, err := net.Listen("tcp", addr)
	must(err)
	port := ln.Addr().(*net.TCPAddr).Port
	// The guest's URL; scripts read this line.
	fmt.Printf("https://10.0.2.2:%d\n", port)
	os.Stdout.Sync()
	rp := httputil.NewSingleHostReverseProxy(target) // streams bodies, keeps connections alive
	handler := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now()
		rp.ServeHTTP(w, r)
		log.Printf("%s %s %s", r.Method, r.URL.Path, time.Since(start).Round(time.Millisecond))
	})
	srv := &http.Server{Handler: handler, TLSConfig: &tls.Config{Certificates: []tls.Certificate{cert}},
		ConnState: func(c net.Conn, s http.ConnState) {
			if s == http.StateNew {
				log.Printf("connection from %s", c.RemoteAddr())
			}
		}}
	log.Fatal(srv.ServeTLS(ln, "", ""))
}

func pemOf(kind string, der []byte) []byte { return pem.EncodeToMemory(&pem.Block{Type: kind, Bytes: der}) }

func write(name string, data []byte) { must(os.WriteFile(filepath.Join(dir, name), data, 0o600)) }

func must(err error) {
	if err != nil {
		log.Fatal(err)
	}
}
