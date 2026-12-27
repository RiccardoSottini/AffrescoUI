package affrescoui.player;

import android.content.Context;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/** The bar over an app joined: the way back to the player, what is open, and one action. */
final class AppBar extends LinearLayout {
	private final Button back;
	private final TextView title;
	private final Button action;

	AppBar(Context context) {
		super(context);
		setOrientation(HORIZONTAL);
		setGravity(Gravity.CENTER_VERTICAL);
		back = button(context);
		title = new TextView(context);
		title.setGravity(Gravity.CENTER);
		title.setMaxLines(2);
		title.setEllipsize(TextUtils.TruncateAt.END);
		title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
		title.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
		action = button(context);
		addView(back, new LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, rowHeight()));
		addView(title, new LayoutParams(0, rowHeight(), 1));
		addView(action, new LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, rowHeight()));
		back.setOnClickListener(view -> PlayerActivity.onBarBack());
		action.setOnClickListener(view -> PlayerActivity.onBarAction());
		setVisibility(GONE);
	}

	/** How tall its row is, in pixels: a finger's 48 units. */
	int rowHeight() {
		return Math.round(48 * getResources().getDisplayMetrics().density);
	}

	/** Shows what it says. */
	void show(String backLabel, String shownTitle, String actionLabel) {
		back.setText("‹ " + backLabel);
		back.setContentDescription(backLabel);
		title.setText(shownTitle);
		action.setText(actionLabel);
		action.setVisibility(actionLabel == null || actionLabel.isEmpty() ? INVISIBLE : VISIBLE);
		setVisibility(VISIBLE);
	}

	/** Takes the colours of the system's look now. */
	void follow() {
		setBackgroundColor(getContext().getColor(R.color.surround));
		title.setTextColor(getContext().getColor(R.color.on_surround));
		back.setTextColor(getContext().getColor(R.color.accent));
		action.setTextColor(getContext().getColor(R.color.accent));
	}

	private static Button button(Context context) {
		Button button = new Button(context, null, android.R.attr.borderlessButtonStyle);
		button.setAllCaps(false);
		button.setMaxLines(2);
		button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
		return button;
	}
}
