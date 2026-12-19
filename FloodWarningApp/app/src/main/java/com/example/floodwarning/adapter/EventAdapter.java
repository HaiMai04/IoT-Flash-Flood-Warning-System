package com.example.floodwarning.adapter;

import android.content.res.ColorStateList;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.core.content.ContextCompat;
import androidx.recyclerview.widget.RecyclerView;

import com.example.floodwarning.R;
import com.example.floodwarning.model.EventHistory;

import java.text.DecimalFormat;
import java.text.DecimalFormatSymbols;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Adapter hiển thị danh sách 20-30 sự kiện gần nhất từ /history/events
 */
public class EventAdapter extends RecyclerView.Adapter<EventAdapter.ViewHolder> {

    private final List<EventHistory> events = new ArrayList<>();
    private final SimpleDateFormat dateFormat =
            new SimpleDateFormat("dd/MM/yyyy HH:mm", Locale.getDefault());
    private final DecimalFormat riskFormat =
            new DecimalFormat("0.##", DecimalFormatSymbols.getInstance());

    public void setEvents(List<EventHistory> newEvents) {
        events.clear();
        if (newEvents != null) {
            events.addAll(newEvents);
        }
        notifyDataSetChanged();
    }

    @NonNull
    @Override
    public ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        View view = LayoutInflater.from(parent.getContext()).inflate(R.layout.item_history_event, parent, false);
        return new ViewHolder(view);
    }

    @Override
    public void onBindViewHolder(@NonNull ViewHolder holder, int position) {
        EventHistory ev = events.get(position);
        if (ev.timestamp > 0) {
            holder.tvTime.setText(dateFormat.format(new Date(ev.timestamp)));
        } else {
            holder.tvTime.setText(R.string.history_unknown_time);
        }

        holder.tvType.setText(getTypeLabel(ev.eventType));
        bindLevel(holder, ev.level);

        holder.tvMessage.setVisibility(ev.message == null ? View.GONE : View.VISIBLE);
        holder.tvMessage.setText(ev.message);

        holder.tvRisk.setVisibility(ev.risk == null ? View.GONE : View.VISIBLE);
        if (ev.risk != null) {
            holder.tvRisk.setText(holder.itemView.getContext().getString(
                    R.string.history_risk_value, riskFormat.format(ev.risk)));
        }
    }

    private static int getTypeLabel(String eventType) {
        if (eventType == null) return R.string.history_type_system;
        switch (eventType) {
            case "LEVEL_CHANGE": return R.string.history_type_level;
            case "NODE_STATUS": return R.string.history_type_node;
            case "RAIN_TIP": return R.string.history_type_rain;
            case "PERIODIC": return R.string.history_type_periodic;
            default: return R.string.history_type_system;
        }
    }

    private static void bindLevel(ViewHolder holder, String level) {
        if (level == null) {
            showUnknownLevel(holder);
            return;
        }

        switch (level) {
            case "NGUY_HIEM":
            case "DANGER":
                showLevel(holder, R.string.visual_secondary_danger, R.drawable.ic_visual_danger,
                        R.color.color_danger, R.color.color_danger_bg);
                break;
            case "CANH_BAO":
            case "WARNING":
                showLevel(holder, R.string.visual_secondary_warning, R.drawable.ic_visual_warning,
                        R.color.history_warning_text, R.color.color_warning_bg);
                break;
            case "AN_TOAN":
            case "SAFE":
                showLevel(holder, R.string.visual_secondary_safe, R.drawable.ic_visual_safe,
                        R.color.color_safe, R.color.color_safe_bg);
                break;
            case "CHUA_DU_DU_LIEU":
                showLevel(holder, R.string.label_nodata, R.drawable.ic_visual_waiting,
                        R.color.text_secondary, R.color.color_gray_bg);
                break;
            case "ONLINE":
                showLevel(holder, R.string.history_online, R.drawable.ic_visual_safe,
                        R.color.color_safe, R.color.color_safe_bg);
                break;
            case "OFFLINE":
                showLevel(holder, R.string.history_offline, R.drawable.ic_visual_offline,
                        R.color.text_secondary, R.color.color_gray_bg);
                break;
            default:
                showUnknownLevel(holder);
        }
    }

    private static void showUnknownLevel(ViewHolder holder) {
        holder.tvLevel.setVisibility(View.GONE);
        setIconAppearance(holder.icon, R.drawable.ic_notifications, R.color.primary,
                R.color.visual_secondary_tile);
    }

    private static void showLevel(ViewHolder holder, int label, int icon, int color, int background) {
        holder.tvLevel.setText(label);
        holder.tvLevel.setTextColor(ContextCompat.getColor(holder.tvLevel.getContext(), color));
        holder.tvLevel.setBackgroundTintList(ColorStateList.valueOf(
                ContextCompat.getColor(holder.tvLevel.getContext(), background)));
        holder.tvLevel.setVisibility(View.VISIBLE);
        setIconAppearance(holder.icon, icon, color, background);
    }

    private static void setIconAppearance(ImageView view, int icon, int color, int background) {
        view.setImageResource(icon);
        view.setImageTintList(ColorStateList.valueOf(ContextCompat.getColor(view.getContext(), color)));
        view.setBackgroundTintList(ColorStateList.valueOf(ContextCompat.getColor(view.getContext(), background)));
    }

    @Override
    public int getItemCount() {
        return events.size();
    }

    static class ViewHolder extends RecyclerView.ViewHolder {
        ImageView icon;
        TextView tvTime;
        TextView tvType;
        TextView tvLevel;
        TextView tvMessage;
        TextView tvRisk;

        public ViewHolder(@NonNull View itemView) {
            super(itemView);
            icon = itemView.findViewById(R.id.item_event_icon);
            tvTime = itemView.findViewById(R.id.item_tv_time);
            tvType = itemView.findViewById(R.id.item_tv_type);
            tvLevel = itemView.findViewById(R.id.item_tv_level);
            tvMessage = itemView.findViewById(R.id.item_tv_message);
            tvRisk = itemView.findViewById(R.id.item_tv_risk);
        }
    }
}
