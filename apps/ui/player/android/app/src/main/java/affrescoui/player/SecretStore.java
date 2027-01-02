package affrescoui.player;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;

import java.security.GeneralSecurityException;
import java.security.KeyStore;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * Keeps one secret: what connects this phone to the computer joined before. It is encrypted (AES-GCM) with a key that
 * the Android Keystore makes and never gives out, in the program's private preferences.
 */
final class SecretStore {
	private static final String KEYSTORE = "AndroidKeyStore";
	private static final String KEY = "joined-computer";
	private static final int IV_BYTES = 12;
	private static final int TAG_BITS = 128;

	private final SharedPreferences preferences;

	SecretStore(Context context) {
		preferences = context.getSharedPreferences(KEY, Context.MODE_PRIVATE);
	}

	/** The secret kept, or nothing: also for one whose key is gone. */
	byte[] read() {
		String kept = preferences.getString(KEY, null);
		if(kept == null) return new byte[0];
		try {
			byte[] bytes = Base64.decode(kept, Base64.NO_WRAP);
			Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
			cipher.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(TAG_BITS, bytes, 0, IV_BYTES));
			return cipher.doFinal(bytes, IV_BYTES, bytes.length - IV_BYTES);
		} catch(GeneralSecurityException | RuntimeException | java.io.IOException error) {
			forget();
			return new byte[0];
		}
	}

	/** Keeps a secret in place of the one before; false if it can't be. */
	boolean keep(byte[] text) {
		try {
			Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
			cipher.init(Cipher.ENCRYPT_MODE, key()); // the Keystore picks the IV
			byte[] iv = cipher.getIV();
			byte[] sealed = cipher.doFinal(text);
			if(iv.length != IV_BYTES) return false;
			byte[] bytes = new byte[iv.length + sealed.length];
			System.arraycopy(iv, 0, bytes, 0, iv.length);
			System.arraycopy(sealed, 0, bytes, iv.length, sealed.length);
			return preferences.edit().putString(KEY, Base64.encodeToString(bytes, Base64.NO_WRAP)).commit();
		} catch(GeneralSecurityException | RuntimeException | java.io.IOException error) {
			return false;
		}
	}

	/** Deletes the secret kept. */
	void forget() {
		preferences.edit().clear().commit();
	}

	/** The key, made the first time. */
	private static SecretKey key() throws GeneralSecurityException, java.io.IOException {
		KeyStore store = KeyStore.getInstance(KEYSTORE);
		store.load(null);
		if(store.getKey(KEY, null) instanceof SecretKey made) return made;
		KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE);
		generator.init(new KeyGenParameterSpec.Builder(KEY,
				KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
				.setBlockModes(KeyProperties.BLOCK_MODE_GCM)
				.setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
				.setKeySize(256)
				.build());
		return generator.generateKey();
	}
}
