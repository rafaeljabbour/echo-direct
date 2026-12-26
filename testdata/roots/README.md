# Certificates for `make unit-roots`

Public ones only, saved so that the test needs no network and gives the same answer in every year (it sets its own date).

- `android9.pem`: the roots of Android 9 (`platform/system/ca-certificates`, tag `android-9.0.0_r61`), as an Echo with that Android has them, or nearly: nobody compared it with
  a real Echo's.
- the others: what each service showed on 2026-12-26, the server's certificate first
  (`openssl s_client -connect <host>:443 -servername <host> -showcerts`).
