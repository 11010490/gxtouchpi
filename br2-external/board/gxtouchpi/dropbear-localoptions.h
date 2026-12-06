/* Dropbear for the GX Touch display (BR2_PACKAGE_DROPBEAR_LOCALOPTIONS_FILE).
 * SSH is only for installing updates and looking around as root, with a key.
 * Left out, not just switched off: password logins (dropbear -s also refuses
 * them), and TCP and agent forwarding, which would let a key holder use the
 * display as a way into the rest of the network. */
#define DROPBEAR_SVR_PASSWORD_AUTH 0
#define DROPBEAR_SVR_LOCALTCPFWD 0
#define DROPBEAR_SVR_REMOTETCPFWD 0
#define DROPBEAR_SVR_AGENTFWD 0
