package affrescoui.player;

import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

import java.nio.charset.StandardCharsets;
import java.util.Locale;

/**
 * The player's one activity: SDL's, which runs the program (libaffrescoui.so), with the link another app opened it
 * with, the place of an open app between the system's bars, and the bar over an app joined.
 */
public final class PlayerActivity extends SDLActivity {
	private SecretStore secrets;
	private AppBar bar;
	private WindowInsets covered; // by the system's bars
	private boolean appOpen; // the first screen draws under the system's bars, an app between them

	/** The bar's way back was pressed. */
	static native void onBarBack();

	/** The bar's other button was pressed. */
	static native void onBarAction();

	@Override
	protected String[] getLibraries() {
		return new String[] {"SDL3", "affrescoui"};
	}

	@Override
	protected void onCreate(Bundle state) {
		// Taken off the intent first: SDL logs the path of a file it was opened with, and a link is a secret
		String link = takeLink(getIntent());
		try {
			Os.setenv("LANG", Locale.getDefault().toLanguageTag(), true); // the program's language
		} catch(ErrnoException error) {
			// it stays in English
		}
		secrets = new SecretStore(this);
		super.onCreate(state);
		if(mBrokenLibraries || mLayout == null) return;
		mSurface.setDefaultFocusHighlightEnabled(false); // else Android darkens the whole picture once a key is used
		bar = new AppBar(this);
		mLayout.addView(bar, new RelativeLayout.LayoutParams(
				ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
		mLayout.setOnApplyWindowInsetsListener((view, insets) -> {
			covered = insets; // what the window's own parts leave to this one: nothing, before Android 15
			place();
			return view.onApplyWindowInsets(insets);
		});
		followNight();
		if(link != null) onNativeDropFile(link);
	}

	@Override
	protected void onNewIntent(Intent intent) {
		super.onNewIntent(intent);
		String link = takeLink(intent);
		if(link != null && !mBrokenLibraries) onNativeDropFile(link);
	}

	@Override
	public void onConfigurationChanged(Configuration configuration) {
		super.onConfigurationChanged(configuration);
		if(bar != null) followNight();
	}

	/**
	 * Takes the link the person opened the player with off an intent. One replayed from the list of recent apps isn't
	 * theirs any more: its code was used.
	 */
	private static String takeLink(Intent intent) {
		if(intent == null || !Intent.ACTION_VIEW.equals(intent.getAction())) return null;
		Uri link = intent.getData();
		intent.setData(null);
		boolean replayed = (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0;
		return link == null || replayed || !"affrescoui".equalsIgnoreCase(link.getScheme()) ? null : link.toString();
	}

	/** Puts the program's surface between the system's bars while an app is open, else over all of the window. */
	@SuppressWarnings("deprecation") // the insets before Android 11
	private void place() {
		if(covered == null || mSurface == null) return;
		int left;
		int top;
		int right;
		int bottom;
		if(Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
			Insets bars = covered.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
			left = bars.left;
			top = bars.top;
			right = bars.right;
			bottom = bars.bottom;
		} else {
			left = covered.getSystemWindowInsetLeft();
			top = covered.getSystemWindowInsetTop();
			right = covered.getSystemWindowInsetRight();
			bottom = covered.getSystemWindowInsetBottom();
		}
		boolean shown = bar.getVisibility() == View.VISIBLE;
		bar.setPadding(left, top, right, 0);
		RelativeLayout.LayoutParams surface = new RelativeLayout.LayoutParams(
				ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
		if(appOpen) surface.setMargins(left, shown ? top + bar.rowHeight() : top, right, bottom);
		mSurface.setLayoutParams(surface);
	}

	/** Follows the system's light or dark look, which changes without a new activity. */
	private void followNight() {
		boolean night = (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
				== Configuration.UI_MODE_NIGHT_YES;
		mLayout.setBackgroundColor(getColor(R.color.surround));
		getWindow().setBackgroundDrawableResource(R.color.surround);
		bar.follow();
		if(Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return; // the theme's
		WindowInsetsController bars = getWindow().getInsetsController();
		int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
				| WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
		if(bars != null) bars.setSystemBarsAppearance(night ? 0 : light, light);
	}

	private static String textOf(byte[] utf8) {
		return new String(utf8, StandardCharsets.UTF_8);
	}

	// What AndroidPhone.cpp calls, from the program's thread. Texts are UTF-8 bytes

	/** Shows an app, with a bar over it that says a title and offers an action, or with none for a null title. */
	void showApp(byte[] back, byte[] title, byte[] action) {
		runOnUiThread(() -> {
			appOpen = true;
			if(title == null) bar.setVisibility(View.GONE);
			else bar.show(textOf(back), textOf(title), textOf(action));
			place();
		});
	}

	/** Shows the first screen again, over all of the window. */
	void showFirstScreen() {
		runOnUiThread(() -> {
			appOpen = false;
			bar.setVisibility(View.GONE);
			place();
		});
	}

	/** Leaves the player as the system's own first screens do: it stays among the recent apps. */
	void leave() {
		runOnUiThread(() -> moveTaskToBack(true));
	}

	/** The secret kept, or nothing. */
	byte[] readSecret() {
		return secrets.read();
	}

	/** Keeps a secret. */
	boolean keepSecret(byte[] text) {
		return secrets.keep(text);
	}

	/** Deletes the secret kept. */
	void forgetSecret() {
		secrets.forget();
	}
}
