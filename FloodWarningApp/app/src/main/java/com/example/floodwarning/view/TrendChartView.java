package com.example.floodwarning.view;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.View;

import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;

import com.example.floodwarning.R;
import com.example.floodwarning.model.TrendSample;

import java.text.DecimalFormat;
import java.text.DecimalFormatSymbols;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/** Vẽ các mẫu Risk hoặc mưa theo thời gian bằng Canvas. */
public class TrendChartView extends View {
    private final List<TrendSample> samples = new ArrayList<>();
    private final Paint linePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint gridPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint thresholdPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path linePath = new Path();
    private final Path fillPath = new Path();
    private final DecimalFormat valueFormat =
            new DecimalFormat("0.##", DecimalFormatSymbols.getInstance());
    private final SimpleDateFormat timeFormat =
            new SimpleDateFormat("HH:mm", Locale.getDefault());
    private final SimpleDateFormat dateTimeFormat =
            new SimpleDateFormat("dd/MM HH:mm", Locale.getDefault());

    private long start;
    private long end;
    private float maxScale;
    private float warningThreshold;
    private float dangerThreshold;
    private String startLabel;
    private String endLabel;
    private String latestLabel;
    private final float density;

    public TrendChartView(Context context) {
        this(context, null);
    }

    public TrendChartView(Context context, @Nullable AttributeSet attrs) {
        this(context, attrs, 0);
    }

    public TrendChartView(Context context, @Nullable AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        density = getResources().getDisplayMetrics().density;
        linePaint.setColor(color(R.color.primary));
        linePaint.setStrokeWidth(dp(2));
        linePaint.setStyle(Paint.Style.STROKE);
        linePaint.setStrokeJoin(Paint.Join.ROUND);

        gridPaint.setColor(color(R.color.chart_grid));
        gridPaint.setStrokeWidth(dp(1));
        thresholdPaint.setStrokeWidth(dp(1));
        thresholdPaint.setPathEffect(new DashPathEffect(new float[]{dp(5), dp(5)}, 0));

        textPaint.setTextSize(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 12,
                getResources().getDisplayMetrics()));
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    }

    public void setData(List<TrendSample> points, long from, long until, float maxValue,
                        String unit, float warnThreshold, float dangerThreshold) {
        samples.clear();
        samples.addAll(points);
        start = from;
        end = until;
        maxScale = maxValue;
        warningThreshold = warnThreshold;
        this.dangerThreshold = dangerThreshold;
        SimpleDateFormat format = until - from >= 6 * 60 * 60 * 1000L ? dateTimeFormat : timeFormat;
        startLabel = format.format(new Date(from));
        endLabel = format.format(new Date(until));
        latestLabel = valueFormat.format(points.get(points.size() - 1).value) + " " + unit;
        setContentDescription(getContext().getString(R.string.trend_chart_accessibility,
                samples.size(), startLabel, endLabel, latestLabel));
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (samples.size() < 2 || end <= start) return;

        float left = dp(8);
        float right = getWidth() - dp(8);
        float top = textPaint.getTextSize() + dp(18);
        float bottom = getHeight() - textPaint.getTextSize() - dp(10);
        if (right <= left || bottom <= top) return;

        canvas.drawLine(left, bottom, right, bottom, gridPaint);
        drawThreshold(canvas, warningThreshold, R.color.history_warning_text,
                R.string.trend_warning_line, left, top, right, bottom);
        drawThreshold(canvas, dangerThreshold, R.color.color_danger,
                R.string.trend_danger_line, left, top, right, bottom);

        linePath.reset();
        fillPath.reset();
        float x = 0;
        float y = 0;
        for (int index = 0; index < samples.size(); index++) {
            TrendSample sample = samples.get(index);
            x = left + (float) (sample.timestamp - start) / (end - start) * (right - left);
            y = bottom - sample.value / maxScale * (bottom - top);
            if (index == 0) {
                linePath.moveTo(x, y);
                fillPath.moveTo(x, bottom);
            }
            linePath.lineTo(x, y);
            fillPath.lineTo(x, y);
        }
        fillPath.lineTo(x, bottom);
        fillPath.close();
        fillPaint.setShader(new LinearGradient(0, top, 0, bottom,
                color(R.color.chart_fill), color(R.color.surface), Shader.TileMode.CLAMP));
        canvas.drawPath(fillPath, fillPaint);
        canvas.drawPath(linePath, linePaint);
        canvas.drawCircle(x, y, dp(3), linePaint);

        textPaint.setColor(color(R.color.text_secondary));
        textPaint.setTextAlign(Paint.Align.RIGHT);
        canvas.drawText(latestLabel, right, textPaint.getTextSize(), textPaint);

        // Hai nhãn thời gian được xếp một dòng khi bề rộng đủ.
        if (textPaint.measureText(startLabel) + textPaint.measureText(endLabel) + dp(8) <= right - left) {
            float baseline = bottom + textPaint.getTextSize() + dp(4);
            canvas.drawText(endLabel, right, baseline, textPaint);
            textPaint.setTextAlign(Paint.Align.LEFT);
            canvas.drawText(startLabel, left, baseline, textPaint);
        }
    }

    private void drawThreshold(Canvas canvas, float value, int colorRes, int label,
                               float left, float top, float right, float bottom) {
        if (value <= 0 || value > maxScale) return;

        float y = bottom - value / maxScale * (bottom - top);
        int lineColor = color(colorRes);
        thresholdPaint.setColor(lineColor);
        canvas.drawLine(left, y, right, y, thresholdPaint);
        textPaint.setColor(lineColor);
        textPaint.setTextAlign(Paint.Align.LEFT);
        canvas.drawText(getContext().getString(label), left + dp(4), y - dp(4), textPaint);
    }

    private float dp(float value) {
        return density * value;
    }

    private int color(int colorRes) {
        return ContextCompat.getColor(getContext(), colorRes);
    }
}
