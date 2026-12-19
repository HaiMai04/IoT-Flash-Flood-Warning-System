package com.example.floodwarning;

import android.Manifest;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.RelativeSizeSpan;
import android.util.TypedValue;
import android.text.SpannableStringBuilder;
import android.text.style.StyleSpan;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;
import androidx.core.graphics.drawable.DrawableCompat;
import androidx.core.view.ViewCompat;
import androidx.core.widget.NestedScrollView;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

import com.example.floodwarning.adapter.EventAdapter;
import com.example.floodwarning.model.FloodData;
import com.example.floodwarning.model.TrendSample;
import com.example.floodwarning.notification.NotificationHelper;
import com.example.floodwarning.view.TrendChartView;
import com.google.android.material.bottomnavigation.BottomNavigationView;
import com.google.android.material.card.MaterialCardView;

import java.text.SimpleDateFormat;
import java.text.DecimalFormat;
import java.text.DecimalFormatSymbols;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Màn hình chính của ứng dụng Cảnh Báo Lũ Quét (Emergency Warning Style).
 * Thiết kế Mobile-first, hỗ trợ 3 Tab chuyên biệt: Tổng quan, Xu hướng, Cảnh báo.
 */
public class MainActivity extends AppCompatActivity {

    private static final int REQ_POST_NOTIFICATIONS = 101;

    // Containers cho 3 Tab
    private NestedScrollView containerOverview;
    private View containerTrends;
    private View containerAlerts;
    private BottomNavigationView bottomNav;

    // Header & Health Strip
    private TextView tvLastUpdated;
    private TextView tvDataAge;
    private TextView tvFreshnessBadge;
    private TextView pillN01;
    private TextView pillN02;
    private TextView pillG01;
    private TextView pill4G;
    private TextView pillFirebase;

    // Stale Banner
    private MaterialCardView bannerStale;

    // Hero Risk Card
    private MaterialCardView cardMainRisk;
    private View tvRiskCaption;
    private ImageView ivRiskState;
    private ImageView ivRiskContours;
    private TextView tvRiskScore;
    private TextView tvRiskBadge;
    private TextView tvRiskAdvisory;

    // 4 Sensor Cards & Detail Toggles
    private MaterialCardView cardRain;
    private TextView tvRainIntensity;
    private TextView tvRainDetailValue;
    private TextView badgeRainLevel;
    private ImageView ivArrowRain;
    private LinearLayout layoutRainDetails;
    private TextView tvRainAccum;
    private TextView tvRainTips;
    private TextView tvRainScore;
    private TextView tvRainContribution;

    private MaterialCardView cardSoil;
    private TextView tvSoilWetness;
    private TextView tvSoilDetailValue;
    private TextView badgeSoilLevel;
    private ImageView ivArrowSoil;
    private LinearLayout layoutSoilDetails;
    private TextView tvSoilAdc;
    private TextView tvSoilScore;
    private TextView tvSoilContribution;

    private MaterialCardView cardTilt;
    private TextView tvTiltDeg;
    private TextView tvTiltDetailValue;
    private TextView badgeTiltLevel;
    private ImageView ivArrowTilt;
    private LinearLayout layoutTiltDetails;
    private TextView tvTiltStatus;
    private TextView tvTiltScore;
    private TextView tvTiltContribution;

    private MaterialCardView cardWater;
    private TextView tvWaterLevel;
    private TextView tvWaterDetailValue;
    private TextView badgeWaterLevel;
    private ImageView ivArrowWater;
    private LinearLayout layoutWaterDetails;
    private TextView tvWaterDist;
    private TextView tvWaterScore;
    private TextView tvWaterContribution;

    // Tab 2: Xu hướng
    private TrendChartView trendChartView;
    private TrendChartView rainChartView;
    private TextView tvRiskTrendState;
    private TextView tvRainTrendState;
    private TextView chipTime1h;
    private TextView chipTime6h;
    private TextView chipTime24h;
    private TextView tvStatMaxRisk;
    private TextView tvStatCurrentRisk;
    private TextView tvStatMinRisk;
    private long selectedTrendWindowMs = 3600000L;
    private List<TrendSample> riskTrendSamples = Collections.emptyList();
    private List<TrendSample> rainTrendSamples = Collections.emptyList();
    private boolean riskTrendLoaded;
    private boolean rainTrendLoaded;
    private boolean riskTrendFailed;
    private boolean rainTrendFailed;
    private long lastTrendMinute = Long.MIN_VALUE;
    private final DecimalFormat trendRiskFormat =
            new DecimalFormat("0.##", DecimalFormatSymbols.getInstance());

    // Tab 3: Cảnh báo
    private RecyclerView recyclerAlerts;
    private TextView tvEmptyAlerts;
    private EventAdapter eventAdapter;
    private boolean historyLoaded;

    private FirebaseDataManager dataManager;
    private FloodData currentData = null;
    private boolean isFirebaseConnected = false;

    private final Handler timerHandler = new Handler(Looper.getMainLooper());
    private final SimpleDateFormat dateFormat = new SimpleDateFormat("dd/MM/yyyy HH:mm:ss", Locale.getDefault());

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);

        initViews();
        setupBottomNavigation();
        setupExpandableSensorCards();
        setupTrendTimeChips();
        setupAlertsRecyclerView();

        // Khởi tạo kênh thông báo (Notification Channel)
        NotificationHelper.createNotificationChannel(this);

        // Xin quyền thông báo trên Android 13+ (POST_NOTIFICATIONS)
        requestNotificationPermission();

        // Khởi tạo và lắng nghe Firebase Realtime Database
        dataManager = new FirebaseDataManager(this);

        dataManager.setOnConnectionChangeListener(connected -> {
            isFirebaseConnected = connected;
            updateConnectionPills();
            if (!historyLoaded) {
                if (connected) {
                    renderSecondaryState(tvEmptyAlerts, R.string.visual_secondary_waiting_title,
                            R.string.history_loading, R.drawable.ic_visual_waiting);
                } else {
                    renderSecondaryState(tvEmptyAlerts, R.string.visual_secondary_offline_title,
                            R.string.history_offline_hint, R.drawable.ic_visual_offline);
                }
            }
            updateTrendChart();
        });

        dataManager.setOnLiveUpdateListener(data -> {
            currentData = data;
            renderLiveUI();
            updateTrendCurrentRisk(dataManager.getEstimatedServerTimeMs());
        });

        dataManager.setOnHistoryUpdateListener((events, failed) -> {
            historyLoaded = true;
            eventAdapter.setEvents(events);
            boolean hasEvents = !events.isEmpty();
            recyclerAlerts.setVisibility(hasEvents ? View.VISIBLE : View.GONE);
            tvEmptyAlerts.setVisibility(hasEvents ? View.GONE : View.VISIBLE);
            if (failed) {
                renderSecondaryState(tvEmptyAlerts, R.string.visual_secondary_unavailable_title,
                        R.string.history_read_error, R.drawable.ic_visual_offline);
            } else {
                renderSecondaryState(tvEmptyAlerts, R.string.visual_secondary_history_empty_title,
                        R.string.history_empty, R.drawable.ic_visual_no_history);
            }
        });
        dataManager.setOnRiskTrendUpdateListener((samples, failed) -> {
            riskTrendSamples = samples;
            riskTrendLoaded = true;
            riskTrendFailed = failed;
            updateTrendChart();
        });
        dataManager.setOnRainTrendUpdateListener((samples, failed) -> {
            rainTrendSamples = samples;
            rainTrendLoaded = true;
            rainTrendFailed = failed;
            updateTrendChart();
        });

        dataManager.startListening();

        // Bộ đếm 1 giây cập nhật thời gian độ trễ dữ liệu
        startAgeTicker();
    }

    private void initViews() {
        containerOverview = findViewById(R.id.container_overview);
        containerTrends = findViewById(R.id.container_trends);
        containerAlerts = findViewById(R.id.container_alerts);
        bottomNav = findViewById(R.id.bottom_navigation);

        tvLastUpdated = findViewById(R.id.tv_last_updated);
        tvDataAge = findViewById(R.id.tv_data_age);
        tvFreshnessBadge = findViewById(R.id.tv_freshness_badge);
        pillN01 = findViewById(R.id.pill_n01);
        pillN02 = findViewById(R.id.pill_n02);
        pillG01 = findViewById(R.id.pill_g01);
        pill4G = findViewById(R.id.pill_4g);
        pillFirebase = findViewById(R.id.pill_firebase);

        bannerStale = findViewById(R.id.banner_stale);

        cardMainRisk = findViewById(R.id.card_main_risk);
        tvRiskCaption = findViewById(R.id.tv_risk_caption);
        ivRiskState = findViewById(R.id.iv_risk_state);
        ivRiskContours = findViewById(R.id.iv_risk_contours);
        tvRiskScore = findViewById(R.id.tv_risk_score);
        tvRiskBadge = findViewById(R.id.tv_risk_badge);
        tvRiskAdvisory = findViewById(R.id.tv_risk_advisory);

        // Card Mưa
        cardRain = findViewById(R.id.card_rain);
        tvRainIntensity = findViewById(R.id.tv_rain_intensity);
        tvRainDetailValue = findViewById(R.id.tv_rain_detail_value);
        badgeRainLevel = findViewById(R.id.badge_rain_level);
        ivArrowRain = findViewById(R.id.iv_arrow_rain);
        layoutRainDetails = findViewById(R.id.layout_rain_details);
        tvRainAccum = findViewById(R.id.tv_rain_accum);
        tvRainTips = findViewById(R.id.tv_rain_tips);
        tvRainScore = findViewById(R.id.tv_rain_score);
        tvRainContribution = findViewById(R.id.tv_rain_contribution);

        // Card Đất
        cardSoil = findViewById(R.id.card_soil);
        tvSoilWetness = findViewById(R.id.tv_soil_wetness);
        tvSoilDetailValue = findViewById(R.id.tv_soil_detail_value);
        badgeSoilLevel = findViewById(R.id.badge_soil_level);
        ivArrowSoil = findViewById(R.id.iv_arrow_soil);
        layoutSoilDetails = findViewById(R.id.layout_soil_details);
        tvSoilAdc = findViewById(R.id.tv_soil_adc);
        tvSoilScore = findViewById(R.id.tv_soil_score);
        tvSoilContribution = findViewById(R.id.tv_soil_contribution);

        // Card Nghiêng
        cardTilt = findViewById(R.id.card_tilt);
        tvTiltDeg = findViewById(R.id.tv_tilt_deg);
        tvTiltDetailValue = findViewById(R.id.tv_tilt_detail_value);
        badgeTiltLevel = findViewById(R.id.badge_tilt_level);
        ivArrowTilt = findViewById(R.id.iv_arrow_tilt);
        layoutTiltDetails = findViewById(R.id.layout_tilt_details);
        tvTiltStatus = findViewById(R.id.tv_tilt_status);
        tvTiltScore = findViewById(R.id.tv_tilt_score);
        tvTiltContribution = findViewById(R.id.tv_tilt_contribution);

        // Card Mực nước
        cardWater = findViewById(R.id.card_water);
        tvWaterLevel = findViewById(R.id.tv_water_level);
        tvWaterDetailValue = findViewById(R.id.tv_water_detail_value);
        badgeWaterLevel = findViewById(R.id.badge_water_level);
        ivArrowWater = findViewById(R.id.iv_arrow_water);
        layoutWaterDetails = findViewById(R.id.layout_water_details);
        tvWaterDist = findViewById(R.id.tv_water_dist);
        tvWaterScore = findViewById(R.id.tv_water_score);
        tvWaterContribution = findViewById(R.id.tv_water_contribution);

        // Tab Xu hướng
        trendChartView = findViewById(R.id.trend_chart_view);
        rainChartView = findViewById(R.id.rain_chart_view);
        tvRiskTrendState = findViewById(R.id.tv_risk_trend_state);
        tvRainTrendState = findViewById(R.id.tv_rain_trend_state);
        chipTime1h = findViewById(R.id.chip_time_1h);
        chipTime6h = findViewById(R.id.chip_time_6h);
        chipTime24h = findViewById(R.id.chip_time_24h);
        tvStatMaxRisk = findViewById(R.id.tv_stat_max_risk);
        tvStatCurrentRisk = findViewById(R.id.tv_stat_current_risk);
        tvStatMinRisk = findViewById(R.id.tv_stat_min_risk);

        // Tab Cảnh báo
        recyclerAlerts = findViewById(R.id.recycler_alerts);
        tvEmptyAlerts = findViewById(R.id.tv_empty_alerts);
        updateConnectionPills();
    }

    private void setupBottomNavigation() {
        bottomNav.setOnItemSelectedListener(item -> showTab(item.getItemId()));
    }

    @Override
    protected void onRestoreInstanceState(@NonNull Bundle savedInstanceState) {
        super.onRestoreInstanceState(savedInstanceState);
        showTab(bottomNav.getSelectedItemId());
    }

    private boolean showTab(int id) {
        boolean showOverview = id == R.id.nav_overview;
        boolean showTrends = id == R.id.nav_trends;
        boolean showAlerts = id == R.id.nav_alerts;
        if (!showOverview && !showTrends && !showAlerts) {
            return false;
        }
        containerOverview.setVisibility(showOverview ? View.VISIBLE : View.GONE);
        containerTrends.setVisibility(showTrends ? View.VISIBLE : View.GONE);
        containerAlerts.setVisibility(showAlerts ? View.VISIBLE : View.GONE);
        if (showTrends) {
            updateTrendChart();
        }
        return true;
    }

    private void setupExpandableSensorCards() {
        ViewCompat.setAccessibilityHeading(findViewById(R.id.heading_sensors), true);
        ViewCompat.setAccessibilityHeading(findViewById(R.id.heading_connections), true);
        Configuration configuration = getResources().getConfiguration();
        if (configuration.screenWidthDp < 320 || configuration.fontScale >= 1.3f) {
            stackSensorTiles(findViewById(R.id.visual_sensor_row_1));
            stackSensorTiles(findViewById(R.id.visual_sensor_row_2));
        }
        setupExpandableSensorCard(cardRain, layoutRainDetails, ivArrowRain, R.id.close_rain_details);
        setupExpandableSensorCard(cardSoil, layoutSoilDetails, ivArrowSoil, R.id.close_soil_details);
        setupExpandableSensorCard(cardTilt, layoutTiltDetails, ivArrowTilt, R.id.close_tilt_details);
        setupExpandableSensorCard(cardWater, layoutWaterDetails, ivArrowWater, R.id.close_water_details);
    }

    private void stackSensorTiles(LinearLayout row) {
        int gap = getResources().getDimensionPixelSize(R.dimen.visual_grid_gap);
        row.setOrientation(LinearLayout.VERTICAL);
        for (int index = 0; index < row.getChildCount(); index++) {
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            params.topMargin = index == 0 ? 0 : gap;
            row.getChildAt(index).setLayoutParams(params);
        }
    }

    private void setupExpandableSensorCard(View card, View details, ImageView arrow, int closeId) {
        ViewCompat.setStateDescription(card, getString(R.string.sensor_details_collapsed));
        card.setOnClickListener(view -> {
            boolean expand = details.getVisibility() != View.VISIBLE;
            details.setVisibility(expand ? View.VISIBLE : View.GONE);
            arrow.setImageResource(expand ? R.drawable.ic_chevron_up : R.drawable.ic_chevron_down);
            ViewCompat.setStateDescription(card, getString(expand
                    ? R.string.sensor_details_expanded : R.string.sensor_details_collapsed));
            if (expand) scrollToOverviewView(details);
        });
        details.findViewById(closeId).setOnClickListener(view -> {
            card.performClick();
            scrollToOverviewView(card);
        });
    }

    private void scrollToOverviewView(View target) {
        containerOverview.post(() -> {
            if (target.getVisibility() != View.VISIBLE) return;
            Rect bounds = new Rect();
            target.getDrawingRect(bounds);
            containerOverview.offsetDescendantRectToMyCoords(target, bounds);
            containerOverview.smoothScrollTo(0, bounds.top);
        });
    }

    private void setupTrendTimeChips() {
        chipTime1h.setOnClickListener(v -> selectTrendWindow(3600000L, chipTime1h, chipTime6h, chipTime24h));
        chipTime6h.setOnClickListener(v -> selectTrendWindow(21600000L, chipTime6h, chipTime1h, chipTime24h));
        chipTime24h.setOnClickListener(v -> selectTrendWindow(86400000L, chipTime24h, chipTime1h, chipTime6h));
        chipTime1h.setSelected(true);
    }

    private void selectTrendWindow(long windowMs, TextView selected, TextView unsel1, TextView unsel2) {
        selectedTrendWindowMs = windowMs;
        selected.setSelected(true);
        unsel1.setSelected(false);
        unsel2.setSelected(false);
        selected.setTextColor(ContextCompat.getColor(this, R.color.primary));
        selected.setTypeface(null, android.graphics.Typeface.BOLD);

        unsel1.setTextColor(ContextCompat.getColor(this, R.color.text_secondary));
        unsel1.setTypeface(null, android.graphics.Typeface.NORMAL);

        unsel2.setTextColor(ContextCompat.getColor(this, R.color.text_secondary));
        unsel2.setTypeface(null, android.graphics.Typeface.NORMAL);

        updateTrendChart();
    }

    private void setupAlertsRecyclerView() {
        eventAdapter = new EventAdapter();
        recyclerAlerts.setLayoutManager(new LinearLayoutManager(this));
        recyclerAlerts.setAdapter(eventAdapter);
    }

    private void renderLiveUI() {
        if (currentData == null) return;

        long now = dataManager.getEstimatedServerTimeMs();
        boolean hasTimestamp = currentData.updatedAt > 0;
        boolean isStale = currentData.isStale(now);
        if (hasTimestamp) {
            tvLastUpdated.setText(getString(R.string.home_updated_at,
                    dateFormat.format(new Date(currentData.updatedAt))));
            long ageSeconds = Math.max(0, (now - currentData.updatedAt) / 1000);
            tvDataAge.setText(ageSeconds < 60
                    ? getString(R.string.home_age_seconds, ageSeconds)
                    : getString(R.string.home_age_minutes, ageSeconds / 60));
        } else {
            tvLastUpdated.setText(R.string.home_waiting);
        }
        tvDataAge.setVisibility(hasTimestamp ? View.VISIBLE : View.GONE);
        boolean hasStationData = !"NEVER".equals(currentData.n1Status)
                || !"NEVER".equals(currentData.n2Status);
        bannerStale.setVisibility(isStale && (hasTimestamp || hasStationData) ? View.VISIBLE : View.GONE);
        updateConnectionPills();
        renderRisk(now, isStale);
        renderSensorCards();
    }

    private void renderRisk(long now, boolean isStale) {
        if (currentData.hasSufficientData(now)) {
            switch (currentData.riskLevel) {
                case "AN_TOAN":
                    renderRiskCard(R.string.label_safe, R.color.color_safe, R.color.color_safe_bg,
                            R.color.color_safe_border, R.drawable.ic_visual_safe,
                            R.string.visual_hero_safe_message, true);
                    return;
                case "CANH_BAO":
                    renderRiskCard(R.string.label_warning, R.color.color_warning, R.color.color_warning_bg,
                            R.color.color_warning_border, R.drawable.ic_visual_warning,
                            R.string.visual_hero_warning_message, true);
                    return;
                case "NGUY_HIEM":
                    renderRiskCard(R.string.label_danger, R.color.color_danger, R.color.color_danger_bg,
                            R.color.color_danger_border, R.drawable.ic_visual_danger,
                            R.string.visual_hero_danger_message, true);
                    return;
                default:
                    break;
            }
        }
        int unavailableIcon = isStale && currentData.updatedAt > 0
                ? R.drawable.ic_visual_stale : R.drawable.ic_visual_waiting;
        renderRiskCard(R.string.visual_hero_waiting, R.color.color_gray, R.color.color_gray_bg,
                R.color.color_gray_border, unavailableIcon, R.string.visual_hero_waiting_message, false);
    }

    private void renderRiskCard(int label, int foreground, int background, int border, int icon,
                                int advisory, boolean showScore) {
        cardMainRisk.setCardBackgroundColor(ContextCompat.getColor(this, background));
        cardMainRisk.setStrokeColor(ContextCompat.getColor(this, border));
        int textColor = ContextCompat.getColor(this, foreground);
        ColorStateList tint = ColorStateList.valueOf(textColor);
        ivRiskState.setImageResource(icon);
        ivRiskState.setImageTintList(tint);
        ivRiskContours.setImageTintList(tint);
        tvRiskScore.setTextColor(textColor);
        tvRiskBadge.setTextColor(textColor);
        String level = getString(label);
        if (!TextUtils.equals(tvRiskBadge.getText(), level)) {
            tvRiskBadge.setText(level);
        }
        tvRiskCaption.setVisibility(showScore ? View.VISIBLE : View.GONE);
        tvRiskScore.setVisibility(showScore ? View.VISIBLE : View.GONE);
        if (showScore) {
            String value = String.format(Locale.getDefault(), "%.1f", currentData.riskScore);
            SpannableString score = new SpannableString(value + " " + getString(R.string.label_risk_max));
            score.setSpan(new RelativeSizeSpan(0.45f), value.length() + 1, score.length(),
                    Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            tvRiskScore.setText(score);
        } else {
            tvRiskScore.setText(null);
        }
        tvRiskAdvisory.setText(advisory);
    }

    private void renderSensorCards() {
        boolean hasN01 = !"NEVER".equals(currentData.n1Status);
        boolean hasRain = hasN01 && currentData.rainIntensity != null;
        boolean hasSoil = hasN01 && currentData.soilCalibrated && currentData.soilWetness != null
                && currentData.soilWetness >= 0 && currentData.soilWetness <= 100;
        boolean hasTilt = hasN01 && currentData.tiltDeg != null && currentData.tiltDeg >= 0;
        boolean hasWater = !"NEVER".equals(currentData.n2Status) && currentData.n2SensorValid
                && currentData.waterLevelMm != null && currentData.waterLevelMm >= 0;

        setSensorValue(tvRainIntensity, tvRainDetailValue, hasRain,
                hasRain ? formatMeasurement(currentData.rainIntensity, "%.1f mm/h")
                        : getString(R.string.sensor_missing));
        tvRainAccum.setText(formatMeasurement(hasN01 ? currentData.rainAccumulated : null, "%.2f mm"));
        tvRainTips.setText(formatMeasurement(hasN01 ? currentData.rainTips : null, "%d"));
        tvRainScore.setText(formatMeasurement(hasN01 ? currentData.scoreRain : null, "%.1f / 100"));
        setSensorBadge(badgeRainLevel, hasRain ? currentData.scoreRain : null,
                R.string.visual_sensor_high, R.string.visual_sensor_medium, R.string.visual_sensor_normal);

        setSensorValue(tvSoilWetness, tvSoilDetailValue, hasSoil,
                hasSoil ? formatMeasurement(currentData.soilWetness, "%.1f %%")
                        : getString(hasN01 ? R.string.sensor_soil_uncalibrated : R.string.sensor_missing));
        tvSoilAdc.setText(formatMeasurement(hasN01 ? currentData.soilAdc : null, "%d"));
        tvSoilScore.setText(formatMeasurement(hasSoil ? currentData.scoreSoil : null, "%.0f / 100"));
        setSensorBadge(badgeSoilLevel, hasSoil ? currentData.scoreSoil : null,
                R.string.sensor_soil_saturated, R.string.sensor_soil_high, R.string.visual_sensor_normal);

        setSensorValue(tvTiltDeg, tvTiltDetailValue, hasTilt,
                hasTilt ? formatMeasurement(currentData.tiltDeg, "%.1f°")
                        : getString(R.string.sensor_missing));
        Double tiltScore = hasTilt ? currentData.scoreTilt : null;
        tvTiltScore.setText(formatMeasurement(tiltScore, "%.0f / 100"));
        int tiltStatus = R.string.home_empty_value;
        if (tiltScore != null) {
            if (tiltScore >= 100) tiltStatus = R.string.sensor_tilt_slide_detail;
            else if (tiltScore >= 50) tiltStatus = R.string.sensor_tilt_moving_detail;
            else tiltStatus = R.string.sensor_tilt_stable_detail;
        }
        tvTiltStatus.setText(tiltStatus);
        setSensorBadge(badgeTiltLevel, tiltScore, R.string.sensor_tilt_slide,
                R.string.sensor_tilt_moving, R.string.sensor_tilt_stable);

        setSensorValue(tvWaterLevel, tvWaterDetailValue, hasWater,
                hasWater ? formatMeasurement(currentData.waterLevelMm, "%d mm")
                        : getString(R.string.sensor_invalid));
        if (hasWater) {
            setSensorBadge(badgeWaterLevel, currentData.scoreWater,
                    R.string.sensor_water_flood, R.string.sensor_water_rising, R.string.visual_sensor_normal);
        } else {
            setVisualBadge(badgeWaterLevel, R.string.visual_sensor_invalid,
                    R.color.color_gray, R.color.color_gray_bg, 0);
        }
        tvWaterDist.setText(formatMeasurement(hasWater ? currentData.distanceMm : null, "%d mm"));
        tvWaterScore.setText(formatMeasurement(hasWater ? currentData.scoreWater : null, "%.0f / 100"));

        tvRainContribution.setText(formatMeasurement(currentData.contributionRain, "%.2f"));
        tvSoilContribution.setText(formatMeasurement(currentData.contributionSoil, "%.2f"));
        tvTiltContribution.setText(formatMeasurement(currentData.contributionTilt, "%.2f"));
        tvWaterContribution.setText(formatMeasurement(currentData.contributionWater, "%.2f"));
    }

    private String formatMeasurement(Number value, String format) {
        return value == null ? getString(R.string.home_empty_value)
                : String.format(Locale.getDefault(), format, value);
    }

    private void setSensorValue(TextView summary, TextView detail, boolean available, String value) {
        int size = available ? R.dimen.visual_sensor_value_size : R.dimen.visual_sensor_empty_size;
        float textSize = getResources().getDimension(size);
        summary.setTextSize(TypedValue.COMPLEX_UNIT_PX, textSize);
        detail.setTextSize(TypedValue.COMPLEX_UNIT_PX, textSize);
        int unit = value.indexOf(' ') + 1;
        CharSequence display = value;
        if (available && unit > 0) {
            SpannableString formatted = new SpannableString(value);
            formatted.setSpan(new RelativeSizeSpan(0.57f), unit, value.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            display = formatted;
        }
        summary.setText(display);
        detail.setText(display);
    }

    private void setSensorBadge(TextView badge, Double score, int high, int medium, int normal) {
        if (score == null) setVisualBadge(badge, R.string.visual_sensor_unavailable,
                R.color.color_gray, R.color.color_gray_bg, 0);
        else if (score >= 100) setVisualBadge(badge, high, R.color.color_danger, R.color.color_danger_bg, 0);
        else if (score >= 50) setVisualBadge(badge, medium, R.color.color_warning, R.color.color_warning_bg, 0);
        else setVisualBadge(badge, normal, R.color.color_safe, R.color.color_safe_bg, 0);
    }

    private void setVisualBadge(TextView badge, int label, int color, int surface, int icon) {
        CharSequence value = getText(label);
        if (!TextUtils.equals(badge.getText(), value)) {
            badge.setText(value);
            applyBadgeAppearance(badge, color, surface, icon);
        }
    }

    private void applyBadgeAppearance(TextView badge, int color, int surface, int icon) {
        int foreground = ContextCompat.getColor(this, color);
        badge.setTextColor(foreground);
        ViewCompat.setBackgroundTintList(badge, ColorStateList.valueOf(ContextCompat.getColor(this, surface)));
        Drawable marker = icon == 0 ? null : ContextCompat.getDrawable(this, icon);
        if (marker != null) {
            marker = marker.mutate();
            DrawableCompat.setTint(marker, foreground);
            int size = Math.round(11 * getResources().getDisplayMetrics().density);
            marker.setBounds(0, 0, size, size);
        }
        badge.setCompoundDrawablePadding(Math.round(2 * getResources().getDisplayMetrics().density));
        badge.setCompoundDrawablesRelative(marker, null, null, null);
    }

    private void updateConnectionPills() {
        boolean hasGatewayData = currentData != null && currentData.updatedAt > 0;
        ConnectionStatus gateway = ConnectionStatus.WAITING;
        ConnectionStatus cellular = ConnectionStatus.WAITING;
        ConnectionStatus n01 = ConnectionStatus.WAITING;
        ConnectionStatus n02 = ConnectionStatus.WAITING;
        if (hasGatewayData) {
            long now = dataManager.getEstimatedServerTimeMs();
            boolean gatewayStale = currentData.isStale(now);
            gateway = gatewayStale ? ConnectionStatus.STALE : ConnectionStatus.fromOnline(currentData.gwOnline);
            cellular = gatewayStale ? ConnectionStatus.STALE
                    : currentData.gwOnline ? ConnectionStatus.fromOnline(currentData.gwCellular) : ConnectionStatus.WAITING;
            n01 = nodeConnectionStatus(currentData.n1Status, currentData.n1Online, gatewayStale);
            n02 = nodeConnectionStatus(currentData.n2Status, currentData.n2Online, gatewayStale);
        }
        setPill(pillN01, R.string.connection_n01, R.string.connection_name_n01, n01);
        setPill(pillN02, R.string.connection_n02, R.string.connection_name_n02, n02);
        setPill(pillG01, R.string.connection_gateway, R.string.connection_name_gateway, gateway);
        setPill(pill4G, R.string.connection_cellular, R.string.connection_name_cellular, cellular);
        setPill(pillFirebase, R.string.connection_firebase, R.string.connection_name_firebase,
                ConnectionStatus.fromOnline(isFirebaseConnected));
        if (gateway == ConnectionStatus.STALE) {
            setVisualBadge(tvFreshnessBadge, R.string.visual_stale,
                    R.color.color_warning, R.color.color_warning_bg, R.drawable.ic_visual_stale);
        } else if (!isFirebaseConnected) {
            setVisualBadge(tvFreshnessBadge, R.string.visual_offline,
                    R.color.color_danger, R.color.color_danger_bg, R.drawable.ic_visual_offline);
        } else if (gateway == ConnectionStatus.ONLINE) {
            setVisualBadge(tvFreshnessBadge, R.string.visual_live,
                    R.color.color_safe, R.color.color_safe_bg, R.drawable.ic_visual_safe);
        } else {
            setVisualBadge(tvFreshnessBadge, R.string.visual_waiting,
                    R.color.color_gray, R.color.color_gray_bg, R.drawable.ic_visual_waiting);
        }
    }

    private ConnectionStatus nodeConnectionStatus(String status, boolean online, boolean gatewayStale) {
        if ("NEVER".equals(status)) return ConnectionStatus.WAITING;
        if (gatewayStale || "STALE".equals(status)) return ConnectionStatus.STALE;
        return ConnectionStatus.fromOnline(online);
    }

    private void setPill(TextView view, int shortName, int fullName, ConnectionStatus status) {
        int statusLabel = shortName == R.string.connection_cellular && status == ConnectionStatus.ONLINE
                ? R.string.connection_cellular_online : status.label;
        String label = getString(R.string.connection_status_format, getString(shortName), getString(statusLabel));
        if (!TextUtils.equals(view.getText(), label)) {
            view.setText(label);
            view.setContentDescription(getString(R.string.connection_description_format,
                    getString(fullName), getString(status.description)));
            applyBadgeAppearance(view, status.color, status.surface, status.icon);
        }
    }

    private enum ConnectionStatus {
        ONLINE(R.string.connection_online, R.string.connection_online_description,
                R.color.color_safe, R.color.color_safe_bg, R.drawable.ic_visual_safe),
        OFFLINE(R.string.connection_offline, R.string.connection_offline_description,
                R.color.color_danger, R.color.color_danger_bg, R.drawable.ic_visual_offline),
        WAITING(R.string.connection_waiting, R.string.connection_waiting_description,
                R.color.color_gray, R.color.color_gray_bg, R.drawable.ic_visual_waiting),
        STALE(R.string.connection_stale, R.string.connection_stale_description,
                R.color.color_warning, R.color.color_warning_bg, R.drawable.ic_visual_stale);

        final int label;
        final int description;
        final int color;
        final int surface;
        final int icon;

        ConnectionStatus(int label, int description, int color, int surface, int icon) {
            this.label = label;
            this.description = description;
            this.color = color;
            this.surface = surface;
            this.icon = icon;
        }

        static ConnectionStatus fromOnline(boolean online) {
            return online ? ONLINE : OFFLINE;
        }
    }

    private void updateTrendChart() {
        if (containerTrends.getVisibility() != View.VISIBLE) return;

        long now = dataManager.getEstimatedServerTimeMs();
        lastTrendMinute = now / 60000L;
        long start = now - selectedTrendWindowMs;
        List<TrendSample> riskPoints = samplesInWindow(riskTrendSamples, start, now, 100f);
        List<TrendSample> rainPoints = samplesInWindow(rainTrendSamples, start, now, Float.MAX_VALUE);

        float highestRisk = 0f;
        float lowestRisk = 100f;
        for (TrendSample sample : riskPoints) {
            highestRisk = Math.max(highestRisk, sample.value);
            lowestRisk = Math.min(lowestRisk, sample.value);
        }
        tvStatMaxRisk.setText(riskPoints.isEmpty()
                ? getString(R.string.trend_unavailable_value) : trendRiskFormat.format(highestRisk));
        tvStatMinRisk.setText(riskPoints.isEmpty()
                ? getString(R.string.trend_unavailable_value) : trendRiskFormat.format(lowestRisk));
        updateTrendCurrentRisk(now);

        if (showTrendState(trendChartView, tvRiskTrendState, riskPoints, riskTrendLoaded, riskTrendFailed)) {
            trendChartView.setData(riskPoints, start, now, 100f, getString(R.string.trend_risk_unit), 40f, 70f);
        }
        if (showTrendState(rainChartView, tvRainTrendState, rainPoints, rainTrendLoaded, rainTrendFailed)) {
            float maxRain = 10f;
            for (TrendSample sample : rainPoints) {
                maxRain = Math.max(maxRain, sample.value);
            }
            rainChartView.setData(rainPoints, start, now, maxRain, getString(R.string.trend_rain_unit), 0f, 0f);
        }
    }

    private void updateTrendCurrentRisk(long now) {
        if (containerTrends.getVisibility() != View.VISIBLE) return;

        String riskText = getString(R.string.trend_unavailable_value);
        if (isFirebaseConnected && currentData != null && currentData.hasSufficientData(now)
                && currentData.riskScore != null) {
            riskText = trendRiskFormat.format(currentData.riskScore);
        }
        tvStatCurrentRisk.setText(riskText);
    }

    private static List<TrendSample> samplesInWindow(
            List<TrendSample> samples, long start, long end, float highestAllowed) {
        List<TrendSample> window = new ArrayList<>();
        for (TrendSample sample : samples) {
            if (sample.timestamp < start || sample.timestamp > end
                    || sample.value < 0f || sample.value > highestAllowed) continue;

            // Firebase trả về thứ tự timestamp. Chọn một mẫu nếu nhiều điểm trùng thời gian.
            int count = window.size();
            if (count > 0 && window.get(count - 1).timestamp == sample.timestamp) {
                window.set(count - 1, sample);
            } else {
                window.add(sample);
            }
        }
        return window;
    }

    private boolean showTrendState(TrendChartView chart, TextView message, List<TrendSample> points,
                                   boolean loaded, boolean failed) {
        boolean showChart = points.size() >= 2;
        chart.setVisibility(showChart ? View.VISIBLE : View.GONE);
        message.setVisibility(showChart ? View.GONE : View.VISIBLE);
        if (showChart) return true;

        if (failed) {
            renderSecondaryState(message, R.string.visual_secondary_unavailable_title,
                    R.string.trend_read_error, R.drawable.ic_visual_offline);
        } else if (loaded) {
            renderSecondaryState(message, R.string.visual_secondary_empty_title,
                    R.string.trend_empty, R.drawable.ic_visual_no_history);
        } else if (isFirebaseConnected) {
            renderSecondaryState(message, R.string.visual_secondary_waiting_title,
                    R.string.trend_loading, R.drawable.ic_visual_waiting);
        } else {
            renderSecondaryState(message, R.string.visual_secondary_offline_title,
                    R.string.trend_waiting_connection, R.drawable.ic_visual_offline);
        }
        return false;
    }

    private void renderSecondaryState(TextView view, int title, int detail, int icon) {
        SpannableStringBuilder label = new SpannableStringBuilder(getText(title));
        label.setSpan(new StyleSpan(Typeface.BOLD), 0, label.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        label.append('\n').append(getText(detail));
        view.setCompoundDrawablesRelativeWithIntrinsicBounds(icon, 0, 0, 0);
        view.setText(label);
    }

    private void startAgeTicker() {
        timerHandler.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (currentData != null) {
                    renderLiveUI();
                }
                if (containerTrends.getVisibility() == View.VISIBLE) {
                    long now = dataManager.getEstimatedServerTimeMs();
                    if (now / 60000L != lastTrendMinute) {
                        updateTrendChart();
                    } else {
                        updateTrendCurrentRisk(now);
                    }
                }
                timerHandler.postDelayed(this, 1000);
            }
        }, 1000);
    }

    private void requestNotificationPermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS)
                    != PackageManager.PERMISSION_GRANTED) {
                ActivityCompat.requestPermissions(this,
                        new String[]{Manifest.permission.POST_NOTIFICATIONS},
                        REQ_POST_NOTIFICATIONS);
            }
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, @NonNull String[] permissions, @NonNull int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_POST_NOTIFICATIONS) {
            if (grantResults.length > 0 && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
                if (dataManager != null) {
                    dataManager.notifyForLiveData(currentData);
                }
                Toast.makeText(this, "Đã kích hoạt cảnh báo khẩn cấp", Toast.LENGTH_SHORT).show();
            } else {
                Toast.makeText(this, "Vui lòng cho phép quyền thông báo để nhận cảnh báo lũ quét!", Toast.LENGTH_LONG).show();
            }
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        timerHandler.removeCallbacksAndMessages(null);
        if (dataManager != null) {
            dataManager.stopListening();
        }
    }
}
