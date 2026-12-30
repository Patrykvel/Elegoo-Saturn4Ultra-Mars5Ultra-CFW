/* Dropbear options for the optional SSH server (tools/build_ssh.sh): key login only, Ed25519 only, a plain shell and nothing else. */
#define DROPBEAR_SVR_PASSWORD_AUTH 0          /* no password login in the program at all */
#define DROPBEAR_SVR_PUBKEY_OPTIONS 0
#define ED25519_PRIV_FILENAME "/customer/mod/ssh/hostkey"      /* made on the printer (-R) */
#define DROPBEAR_SMALL_CODE 1
#define DROPBEAR_ED25519 1
#define DROPBEAR_RSA 0
#define DROPBEAR_ECDSA 0
#define DROPBEAR_SK_KEYS 0
#define DROPBEAR_CURVE25519 1
#define DROPBEAR_MLKEM768 0
#define DROPBEAR_SNTRUP761 0
#define DROPBEAR_DH_GROUP14_SHA256 0
#define DROPBEAR_ECDH 0
#define DROPBEAR_ENABLE_CBC_MODE 0
#define DROPBEAR_ENABLE_GCM_MODE 0
#define DROPBEAR_AES256 0
#define DROPBEAR_SHA1_HMAC 0
#define DROPBEAR_SHA2_512_HMAC 0
/* the printer is not a jump host */
#define DROPBEAR_SVR_LOCALTCPFWD 0
#define DROPBEAR_SVR_REMOTETCPFWD 0
#define DROPBEAR_SVR_LOCALSTREAMFWD 0
#define DROPBEAR_SVR_REMOTESTREAMFWD 0
#define DROPBEAR_SVR_AGENTFWD 0
#define DROPBEAR_SFTPSERVER 0
#define INETD_MODE 0
#define DO_MOTD 0
