// Local HTTPS for reader-hub in the emulator, with a throwaway CA that only a TEST firmware trusts
// (mise run build-tls). Go's crypto/tls defaults, as Caddy in front of the production reader-hub uses Go's TLS
// stack: 16 KB records (no max_fragment_length). Stdlib only.
//
//	go run dev/tlstest.go ca                      # dev/out/tls/ once: CA, chain, key, reader_hub_test_ca.h
//	go run dev/tlstest.go proxy <upstream> [addr] # HTTPS on addr (default 127.0.0.1:0) in front of upstream
//
// The chain is shaped as Let's Encrypt's RSA one (production's Caddy has key_type rsa2048): an RSA-4096 root
// (as ISRG Root X1), an RSA-2048 intermediate (as R11) and leaf, sha256WithRSAEncryption, for 10.0.2.2 (the host
// as eink-qemu's guest sees it) and 127.0.0.1.
package main

import (
	"crypto/rand"
	"crypto/rsa"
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
	"runtime"
	"time"
)

// dev/out/tls next to this file, whatever the working directory.
var dir = func() string { _, file, _, _ := runtime.Caller(0); return filepath.Join(filepath.Dir(file), "out/tls") }()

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
	if _, err := os.Stat(filepath.Join(dir, "reader_hub_test_ca.h")); err == nil {
		fmt.Println(dir, "already has a CA; delete it for a new one (and rebuild the TEST firmware)")
		return
	}
	must(os.MkdirAll(dir, 0o755))
	// The guest's clock comes from the host (--rtc now): an hour of slack, the leaf valid 90 days.
	now := time.Now().Add(-time.Hour)
	rootKey, interKey, leafKey := newKey(4096), newKey(2048), newKey(2048)
	root := issue(rootKey, &x509.Certificate{
		Subject: pkix.Name{CommonName: "reader-xteink test root"}, IsCA: true,
		KeyUsage: x509.KeyUsageCertSign, BasicConstraintsValid: true,
		NotBefore: now, NotAfter: now.AddDate(5, 0, 0),
	}, nil, rootKey)
	inter := issue(interKey, &x509.Certificate{
		Subject: pkix.Name{CommonName: "reader-xteink test intermediate"}, IsCA: true, MaxPathLenZero: true,
		KeyUsage: x509.KeyUsageCertSign | x509.KeyUsageDigitalSignature, BasicConstraintsValid: true,
		NotBefore: now, NotAfter: now.AddDate(3, 0, 0),
	}, root, rootKey)
	leaf := issue(leafKey, &x509.Certificate{
		Subject: pkix.Name{CommonName: "10.0.2.2"},
		// wolfSSL's domain check reads DNS names only (no WOLFSSL_IP_ALT_NAME in the firmware): the IPs as both.
		DNSNames:    []string{"10.0.2.2", "127.0.0.1", "localhost"},
		IPAddresses: []net.IP{net.ParseIP("10.0.2.2"), net.ParseIP("127.0.0.1")},
		KeyUsage:    x509.KeyUsageDigitalSignature | x509.KeyUsageKeyEncipherment,
		ExtKeyUsage: []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth},
		NotBefore:   now, NotAfter: now.AddDate(0, 0, 90),
	}, inter, interKey)

	rootPEM := pemOf("CERTIFICATE", root.Raw)
	write("ca.pem", rootPEM)
	write("chain.pem", append(pemOf("CERTIFICATE", leaf.Raw), pemOf("CERTIFICATE", inter.Raw)...))
	write("key.pem", pemOf("RSA PRIVATE KEY", x509.MarshalPKCS1PrivateKey(leafKey)))
	// Included by src/readerhub/certs.h in place of the ISRG roots when READER_HUB_TEST_CA is defined.
	write("reader_hub_test_ca.h", []byte("// dev/tlstest.go's throwaway CA: TEST firmware only (mise run build-tls).\n"+
		"constexpr char ROOT_CERTS[] = R\"PEM(\n"+string(rootPEM)+")PEM\";\n"))
	fmt.Println("wrote", dir, "(leaf valid until", leaf.NotAfter.Format(time.DateOnly)+")")
}

func newKey(bits int) *rsa.PrivateKey {
	key, err := rsa.GenerateKey(rand.Reader, bits)
	must(err)
	return key
}

// issue signs tmpl (for key) with parentKey; a nil parent self-signs.
func issue(key *rsa.PrivateKey, tmpl, parent *x509.Certificate, parentKey *rsa.PrivateKey) *x509.Certificate {
	var err error
	tmpl.SerialNumber, err = rand.Int(rand.Reader, new(big.Int).Lsh(big.NewInt(1), 64))
	must(err)
	tmpl.SignatureAlgorithm = x509.SHA256WithRSA
	if parent == nil {
		parent = tmpl
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, parent, &key.PublicKey, parentKey)
	must(err)
	cert, err := x509.ParseCertificate(der)
	must(err)
	return cert
}

func proxy(upstream, addr string) {
	target, err := url.Parse(upstream)
	must(err)
	cert, err := tls.LoadX509KeyPair(filepath.Join(dir, "chain.pem"), filepath.Join(dir, "key.pem"))
	must(err)
	ln, err := net.Listen("tcp", addr)
	must(err)
	// The guest's URL; scripts read this line.
	fmt.Printf("https://10.0.2.2:%d\n", ln.Addr().(*net.TCPAddr).Port)
	rp := httputil.NewSingleHostReverseProxy(target) // streams bodies, keeps connections alive
	srv := &http.Server{
		Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			start := time.Now()
			rp.ServeHTTP(w, r)
			log.Printf("%s %s %s", r.Method, r.URL.Path, time.Since(start).Round(time.Millisecond))
		}),
		TLSConfig: &tls.Config{Certificates: []tls.Certificate{cert}},
		ConnState: func(c net.Conn, s http.ConnState) {
			if s == http.StateNew {
				log.Printf("connection from %s", c.RemoteAddr())
			}
		},
	}
	log.Fatal(srv.ServeTLS(ln, "", ""))
}

func pemOf(kind string, der []byte) []byte {
	return pem.EncodeToMemory(&pem.Block{Type: kind, Bytes: der})
}

func write(name string, data []byte) { must(os.WriteFile(filepath.Join(dir, name), data, 0o600)) }

func must(err error) {
	if err != nil {
		log.Fatal(err)
	}
}
